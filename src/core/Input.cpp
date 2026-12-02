#include "core/Input.h"

#include "casting/Actions.h"
#include "core/Bindings.h"
#include "core/GridInventory.h"
#include "core/Keys.h"
#include "core/Util.h"
#include "ui/UI.h"

namespace Input
{
	namespace
	{
		enum class Mode
		{
			kNone,
			kGameplay,
			kBind
		};

		// a slot key that went down while we handled it, so its release is swallowed as well
		struct SlotState
		{
			bool          down{ false };
			Mode          mode{ Mode::kNone };
			std::uint32_t key{ 0 };  // the key that pressed it (with a key combo the first key may be let go first)
		};

		// slot keys, then the Oblivion style cast key and potion key
		std::array<SlotState, kMaxSlots + 2> slotStates{};
		std::chrono::steady_clock::time_point lastSlotKey{};
		std::chrono::steady_clock::time_point lastHotbarKey{};  // slot keys and the Oblivion style cast / potion keys
		std::array<bool, kModifierCount> modifierDown{};
		int                              switchedBar{ -1 };  // extra bar picked with a press-mode key, -1 = main bar
		std::array<bool, kModifierCount> comboKeyDown{};     // key combo mode: the first key is held
		std::array<bool, kModifierCount> comboUsed{};        // key combo mode: the key's press switched the bar, its release is ours too
		bool                             mainBarOpen{ false };      // opened with the main bar key (press mode)
		bool                             mainBarKeyDown{ false };
		bool                             mainBarModifierDown{ false };
		bool                             mainBarKeyUsed{ false };  // the main bar key's press opened / closed the bar: its release is ours too
		std::atomic<bool>                menuBarOpen{ false };     // opened with the menu bar key in a bind menu, closed when they all close
		std::atomic<RE::FormID>          menuSelection{ 0 };       // the open menu's selected item, read in UI tasks (the HUD draws in Present)
		std::atomic<bool>                selectionQueued{ false };

		RE::TESForm* ReadMenuSelection();
		bool                             menuBarKeyUsed{ false };  // the menu bar key's press opened / closed the bar: its release is ours too
		std::uint32_t*                   captureTarget{ nullptr };

		// key combos for slots
		std::set<std::uint32_t> keysDown;           // every key held now
		std::set<std::uint32_t> firstKeysSwallowed;  // first keys whose press was the hotbar's: their release too

		// slot picking
		bool          picking{ false };    // the hold key is held
		int           pickedSlot{ 0 };     // kept between holds
		int           pickedBar{ -1 };     // page while picking: -1 main bar, else the extra bar
		std::uint32_t pickUseDown{ 0 };    // use key whose press used the picked slot (its release ends a concentration spell)

		// Keyboard modifiers can miss their release (alt-tab), so double check them with the OS
		bool KeyboardKeyDown(std::uint32_t a_key)
		{
			const auto scan = a_key >= 0x80 ? (0xE000 | (a_key & 0x7F)) : a_key;
			const auto vk = ::MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
			return vk != 0 && (::GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
		}

		bool TextEntryActive()
		{
			const auto controlMap = RE::ControlMap::GetSingleton();
			return controlMap && controlMap->GetRuntimeData().textEntryCount > 0;
		}

		bool GameplayActive()
		{
			const auto ui = RE::UI::GetSingleton();
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (!ui || !player || player->IsDead() || ui->GameIsPaused() || TextEntryActive()) {
				return false;
			}
			// (the Favorites menu, if it isn't for binding, keeps its keys for the game's hotkeys)
			if (ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
				ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::FavoritesMenu::MENU_NAME) || UI::IsBlockingWindowOpen()) {
				return false;
			}
			const auto controlMap = RE::ControlMap::GetSingleton();
			return !controlMap || controlMap->IsFightingControlsEnabled();
		}

		bool SneakAllows()
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			return !Config::Get().onlyWhileSneaking || (player && player->AsActorState()->IsSneaking());
		}

		Mode CurrentMode()
		{
			// a bind menu with the bar closed (menu bar key): the keys are the menu's
			if (InBindMenu()) {
				return MenuBarOpen() ? Mode::kBind : Mode::kNone;
			}
			return GameplayActive() && SneakAllows() && !Util::HotbarOff() ? Mode::kGameplay : Mode::kNone;
		}

		// Slot keys of the main bar (and extra bar switching) do something: always while binding, in gameplay only
		// while the main bar is open
		bool MainBarUsable(Mode a_mode)
		{
			return a_mode == Mode::kBind || (a_mode == Mode::kGameplay && MainBarOpen());
		}

		// The main bar key opens / closes the main bar (press mode; key combo mode only while its modifier is held) or
		// keeps it open while held (hold mode, the key also reaches the game like extra bar keys). true = swallow the event.
		bool OnMainBarKey(const RE::ButtonEvent* a_button, std::uint32_t a_key)
		{
			const auto& settings = Config::Get();
			if (!settings.mainBarKeyEnabled || settings.mainBarKey == Keys::kNone) {
				return false;
			}
			const bool pressed = a_button->IsPressed();
			if (a_key == settings.mainBarModifier) {
				mainBarModifierDown = pressed;
			}
			if (a_key != settings.mainBarKey) {
				return false;
			}
			mainBarKeyDown = pressed;
			if (settings.mainBarKeyMode == MainBarKeyMode::kHold) {
				return false;
			}
			if (a_button->IsDown()) {
				const bool modifierHeld = settings.mainBarKeyMode != MainBarKeyMode::kCombo || settings.mainBarModifier == Keys::kNone ||
				                          mainBarModifierDown;
				mainBarKeyUsed = modifierHeld && CurrentMode() == Mode::kGameplay;
				if (mainBarKeyUsed) {
					mainBarOpen = !mainBarOpen;
					logs::info("Main bar {} ({})", mainBarOpen ? "opened" : "closed", Keys::Name(a_key));
				}
				return mainBarKeyUsed;
			}
			const bool used = mainBarKeyUsed;
			if (!pressed) {
				mainBarKeyUsed = false;
			}
			return used;
		}

		// The menu bar key opens / closes the bar in the inventory / magic / favorites menu. true = swallow the event.
		bool OnMenuBarKey(const RE::ButtonEvent* a_button, std::uint32_t a_key)
		{
			const auto& settings = Config::Get();
			if (!settings.menuBarKeyEnabled || settings.menuBarKey == Keys::kNone || a_key != settings.menuBarKey) {
				return false;
			}
			if (a_button->IsDown()) {
				menuBarKeyUsed = InBindMenu();
				if (menuBarKeyUsed) {
					menuBarOpen = !menuBarOpen;
					logs::info("Bar in menus {} ({})", menuBarOpen ? "opened" : "closed", Keys::Name(a_key));
				}
				return menuBarKeyUsed;
			}
			const bool used = menuBarKeyUsed;
			if (!a_button->IsPressed()) {
				menuBarKeyUsed = false;
			}
			return used;
		}

		// Key combo mode: the extra bar key only switches while its first key is held (LB + D-pad left)
		bool UsesCombo(const Settings& a_settings, int a_bar)
		{
			return a_settings.modifierToggle[a_bar] && a_settings.modifierCombo[a_bar] && a_settings.modifierComboKeys[a_bar] != Keys::kNone;
		}

		// Extra bar whose key is held (hold mode); they win over a bar picked with a press
		std::optional<int> HeldBar()
		{
			const auto& settings = Config::Get();
			for (int i = 0; i < kModifierCount; ++i) {
				if (settings.modifierEnabled[i] && !settings.modifierToggle[i] && settings.modifierKeys[i] != Keys::kNone && modifierDown[i]) {
					return i;
				}
			}
			return std::nullopt;
		}

		// Extra bar picked with a press-mode key, while that bar is still on and in press mode
		std::optional<int> SwitchedBar()
		{
			const auto& settings = Config::Get();
			if (switchedBar >= 0 && settings.modifierEnabled[switchedBar] && settings.modifierToggle[switchedBar] &&
				settings.modifierKeys[switchedBar] != Keys::kNone) {
				return switchedBar;
			}
			return std::nullopt;
		}

		// ---- slot picking ------------------------------------------------------------------------

		Page PickedPage()
		{
			return pickedBar < 0 ? Bindings::MainPage() : static_cast<Page>(static_cast<int>(Page::kModifier1) + pickedBar);
		}

		// next filled slot in a_dir (1 / -1) from a_from, wrapping; a_from itself if it's the only one, any slot if
		// the bar is empty
		int NextFilled(int a_from, int a_dir, bool a_includeFrom)
		{
			const int count = std::max(1, Config::Get().slotCount);
			for (int step = a_includeFrom ? 0 : 1; step <= count; ++step) {
				const int slot = ((a_from + a_dir * step) % count + count) % count;
				if (Bindings::GetForm(PickedPage(), slot)) {
					return slot;
				}
			}
			return ((a_from + (a_includeFrom ? 0 : a_dir)) % count + count) % count;
		}

		// main bar, then the extra bars that are on
		void SwitchPickedBar(int a_dir)
		{
			const auto&      settings = Config::Get();
			std::vector<int> bars{ -1 };
			for (int i = 0; i < kModifierCount; ++i) {
				if (settings.modifierEnabled[i]) {
					bars.push_back(i);
				}
			}
			const auto it = std::ranges::find(bars, pickedBar);
			const int  index = it == bars.end() ? 0 : static_cast<int>(it - bars.begin());
			const int  size = static_cast<int>(bars.size());
			pickedBar = bars[((index + a_dir) % size + size) % size];
			pickedSlot = NextFilled(pickedSlot, 1, true);
		}

		// Hold key + D-pad: true = the event is the picking's (swallowed)
		bool OnPickKey(const RE::ButtonEvent* a_button, std::uint32_t a_key, Mode a_mode)
		{
			const auto& settings = Config::Get();
			const bool  pressed = a_button->IsPressed();

			// the use key let go (also after the hold key): ends a concentration spell started with it
			if (pickUseDown != 0 && a_key == pickUseDown && !pressed) {
				pickUseDown = 0;
				Actions::OnKeyUp(a_key);
				return true;
			}
			if (!settings.pickEnabled || settings.pickKey == Keys::kNone) {
				picking = false;
				return false;
			}

			if (a_key == settings.pickKey) {
				if (a_button->IsDown()) {
					if (a_mode != Mode::kGameplay) {
						return false;
					}
					picking = true;
					const auto page = CurrentPage();  // starts on the bar in use
					pickedBar = IsExtraBar(page) ? static_cast<int>(page) - static_cast<int>(Page::kModifier1) : -1;
					pickedSlot = NextFilled(std::clamp(pickedSlot, 0, std::max(0, settings.slotCount - 1)), 1, true);
					lastHotbarKey = std::chrono::steady_clock::now();
					return true;
				}
				const bool was = picking;
				if (!pressed) {
					picking = false;
				}
				return was;
			}
			if (!picking || a_mode != Mode::kGameplay) {
				return false;
			}

			const auto step = [&](auto&& a_action) {
				if (a_button->IsDown()) {
					a_action();
					lastHotbarKey = std::chrono::steady_clock::now();
				}
				return true;
			};
			if (a_key == settings.pickPrevKey) {
				return step([] { pickedSlot = NextFilled(pickedSlot, -1, false); });
			}
			if (a_key == settings.pickNextKey) {
				return step([] { pickedSlot = NextFilled(pickedSlot, 1, false); });
			}
			if (a_key == settings.pickPrevBarKey) {
				return step([] { SwitchPickedBar(-1); });
			}
			if (a_key == settings.pickNextBarKey) {
				return step([] { SwitchPickedBar(1); });
			}
			if (a_key == settings.pickUseKey) {
				if (a_button->IsDown()) {
					pickUseDown = a_key;
					lastHotbarKey = lastSlotKey = std::chrono::steady_clock::now();
					const auto page = PickedPage();
					const auto form = Bindings::GetForm(page, pickedSlot);
					logs::info("Key {} -> picked slot {} ({}): {}", Keys::Name(a_key), pickedSlot + 1, Config::PageName(page), form ? form->GetName() : "empty");
					Actions::Use(page, pickedSlot, true, a_key);
				}
				return true;
			}
			return false;
		}

		SlotState& StateOf(int a_slot)
		{
			return a_slot == kReadySpellSlot ? slotStates[kMaxSlots] : a_slot == kReadyPotionSlot ? slotStates[kMaxSlots + 1] : slotStates[a_slot];
		}

		constexpr int kNoSlot = -1;  // not a hotbar key (the pseudo slots are negative too)

		// The slot's key needs its first key held too (key combos for slots)
		bool HasFirstKey(const Settings& a_settings, int a_slot)
		{
			return a_settings.slotCombos && a_settings.slotFirstKeys[a_slot] != Keys::kNone;
		}

		// Slot of a key; the Oblivion style cast / potion keys give their pseudo slots. A key combo whose first key is
		// held wins over the same key alone (LT + D-pad up, D-pad up).
		int FindSlot(std::uint32_t a_key)
		{
			const auto& settings = Config::Get();
			if (settings.keyMode == KeyMode::kOblivion) {
				if (settings.castKey == a_key) {
					return kReadySpellSlot;
				}
				if (settings.potionKey == a_key) {
					return kReadyPotionSlot;
				}
			}
			for (int i = 0; i < settings.slotCount; ++i) {
				if (settings.slotKeys[i] == a_key && HasFirstKey(settings, i) && keysDown.contains(settings.slotFirstKeys[i])) {
					return i;
				}
			}
			for (int i = 0; i < settings.slotCount; ++i) {
				if (settings.slotKeys[i] == a_key && !HasFirstKey(settings, i)) {
					return i;
				}
			}
			return kNoSlot;
		}

		// The slot this key pressed and still holds, kNoSlot if none
		int HeldSlotOf(std::uint32_t a_key)
		{
			for (int i = 0; i < kMaxSlots + 2; ++i) {
				if (slotStates[i].down && slotStates[i].key == a_key) {
					return i < kMaxSlots ? i : i == kMaxSlots ? kReadySpellSlot : kReadyPotionSlot;
				}
			}
			return kNoSlot;
		}

		// The first key of a slot's key combo (and not a slot key by itself)
		bool IsFirstKey(const Settings& a_settings, std::uint32_t a_key)
		{
			for (int i = 0; i < a_settings.slotCount; ++i) {
				if (HasFirstKey(a_settings, i) && a_settings.slotFirstKeys[i] == a_key && a_settings.slotKeys[i] != Keys::kNone) {
					return true;
				}
			}
			return false;
		}

		// The Oblivion style cast / potion key bind to their pseudo slots
		void BindSelection(Page a_page, int a_slot, RE::TESForm* a_form)
		{
			const auto target = a_slot == kReadySpellSlot  ? std::string{ "cast key" } :
			                    a_slot == kReadyPotionSlot ? std::string{ "potion key" } :
			                                                 std::format("slot {} ({})", a_slot + 1, Config::PageName(a_page));
			const auto form = a_form;
			if (!form) {
				logs::info("Bind {}: no selected item found in the open menu", target);
				RE::PlaySound("MAGFailSD");
				return;
			}
			logs::info("Bind {}: {} [{:08X}]", target, form->GetName(), form->GetFormID());
			if (IsReadySlot(a_slot) ? !Bindings::FitsReadySlot(a_slot, form) : !Bindings::IsBindable(form)) {
				RE::PlaySound("MAGFailSD");
				return;
			}
			switch (Bindings::BindFromMenu(a_page, a_slot, form)) {
			case Bindings::MenuBind::kBound:
				RE::PlaySound("UIFavorite");
				break;
			case Bindings::MenuBind::kHandChanged:
				{
					constexpr const char* kHands[] = { "right", "right", "left", "both" };
					logs::info("Bind {}: hand -> {}", target, kHands[static_cast<int>(Bindings::Get(a_page, a_slot).hand)]);
					RE::PlaySound("UIMenuFocus");
				}
				break;
			case Bindings::MenuBind::kCleared:
				RE::PlaySound("UIUnFavorite");
				break;
			case Bindings::MenuBind::kAddedToSet:
				logs::info("Bind {}: added to the gear set ({} items)", target, Bindings::Items(Bindings::Get(a_page, a_slot)).size());
				RE::PlaySound("UIFavorite");
				break;
			case Bindings::MenuBind::kRemovedFromSet:
				logs::info("Bind {}: removed from the gear set", target);
				RE::PlaySound("UIUnFavorite");
				break;
			case Bindings::MenuBind::kSetRefused:
				logs::info("Bind {}: doesn't fit the gear set (full, or the same body part)", target);
				RE::PlaySound("MAGFailSD");
				break;
			}
		}

		// the menu's list is read in a UI task: Scaleform objects are only safe there (the list may be rebuilt meanwhile)
		void Bind(Page a_page, int a_slot)
		{
			SKSE::GetTaskInterface()->AddUITask([a_page, a_slot] { BindSelection(a_page, a_slot, ReadMenuSelection()); });
		}

		// A slot key press uses (or in a menu binds) the slot right away, on the page of the held modifier
		void OnDown(int a_slot, std::uint32_t a_key, Mode a_mode)
		{
			StateOf(a_slot) = { true, a_mode, a_key };
			lastHotbarKey = std::chrono::steady_clock::now();
			if (!IsReadySlot(a_slot)) {
				lastSlotKey = lastHotbarKey;
			}
			const auto page = CurrentPage();
			if (a_mode == Mode::kBind) {
				Bind(page, a_slot);
			} else {
				// one line per press: a press missing from the log never reached the hotbar (another mod took the key)
				const auto form = Bindings::GetForm(page, a_slot);
				logs::info("Key {} -> {} ({}): {}", Keys::Name(a_key), IsReadySlot(a_slot) ? "picked spell / potion" : std::format("slot {}", a_slot + 1),
					Config::PageName(page), form ? form->GetName() : "empty");
				Actions::Use(page, a_slot, true, a_key);
			}
		}
	}

	bool OnInputEvent(RE::InputEvent* a_event)
	{
		if (!a_event || a_event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) {
			return false;
		}
		const auto button = a_event->AsButtonEvent();
		const auto key = button ? Keys::FromEvent(button) : Keys::kNone;
		if (key == Keys::kNone) {
			return false;
		}

		std::scoped_lock lock(Config::Lock());
		auto&            settings = Config::Get();

		if (button->IsPressed()) {
			keysDown.insert(key);
		} else {
			keysDown.erase(key);
		}

		if (captureTarget) {
			if (button->IsDown()) {
				if (key != Keys::kEscape) {
					*captureTarget = (key == Keys::kDelete || key == Keys::kBackspace) ? Keys::kNone : key;
					Config::MarkDirty();
				}
				captureTarget = nullptr;
			}
			return true;
		}

		if (OnMainBarKey(button, key) || OnMenuBarKey(button, key)) {
			return true;
		}
		if (OnPickKey(button, key, CurrentMode())) {
			return true;
		}

		const bool pressed = button->IsPressed();

		// Extra bar keys always reach the game too, except a key combo: its second key only switches the bar (with a
		// controller it's usually a slot key too, like the D-pad), the first key reaches the game.
		bool comboSwitch = false;
		for (int i = 0; i < kModifierCount; ++i) {
			if (!settings.modifierEnabled[i]) {
				continue;
			}
			const bool combo = UsesCombo(settings, i);
			if (combo && settings.modifierComboKeys[i] == key) {
				comboKeyDown[i] = pressed;
			}
			if (settings.modifierKeys[i] != key) {
				continue;
			}
			if (combo) {
				if (button->IsDown()) {
					comboUsed[i] = comboKeyDown[i] && MainBarUsable(CurrentMode());
					if (comboUsed[i]) {
						switchedBar = SwitchedBar() == i ? -1 : i;
						logs::info("Extra bar {} {} ({} + {})", i + 1, switchedBar == i ? "opened" : "closed", Keys::Name(settings.modifierComboKeys[i]),
							Keys::Name(key));
					}
				}
				comboSwitch = comboSwitch || comboUsed[i];
				if (!pressed) {
					comboUsed[i] = false;
				}
			} else if (!settings.modifierToggle[i]) {
				modifierDown[i] = pressed;
			} else if (button->IsDown() && MainBarUsable(CurrentMode())) {
				// press mode: switches to this extra bar, or back to the main bar if it is the current one
				switchedBar = SwitchedBar() == i ? -1 : i;
			}
		}
		if (comboSwitch) {
			return true;
		}

		// a key held / let go after its press used a slot stays that slot's, whatever is held now
		auto slot = button->IsDown() ? kNoSlot : HeldSlotOf(key);
		if (slot == kNoSlot) {
			slot = FindSlot(key);
		}

		// The first key of a key combo: reaches the game, unless slot keys only use the hotbar (then both keys of the
		// combo are the hotbar's) or a menu binds with it
		if (slot == kNoSlot && IsFirstKey(settings, key)) {
			if (button->IsDown()) {
				const auto mode = CurrentMode();
				if (mode == Mode::kBind || (settings.blockGameInput && MainBarUsable(mode))) {
					firstKeysSwallowed.insert(key);
				}
			}
			const bool ours = firstKeysSwallowed.contains(key);
			if (!pressed) {
				firstKeysSwallowed.erase(key);
			}
			return ours;
		}

		if (slot == kNoSlot) {
			return false;
		}

		// the cast / potion key only exist for the hotbar, the game never sees them
		const bool block = IsReadySlot(slot) || settings.blockGameInput;

		if (!pressed) {
			Actions::OnKeyUp(key);
			auto&      state = StateOf(slot);
			const bool wasOurs = state.down;
			state.down = false;
			return wasOurs && (state.mode == Mode::kBind || block);
		}

		// a closed main bar leaves its slot keys to the game; the Oblivion style cast / potion keys keep working
		const auto mode = CurrentMode();
		if (mode == Mode::kNone || (!IsReadySlot(slot) && !MainBarUsable(mode))) {
			return false;
		}
		// Grid Inventory's window: a slot key binds the item under the mouse; with none there it may be typing
		// (search box), so the key stays Grid Inventory's
		if (mode == Mode::kBind && button->IsDown() && GridInventory::MenuOpen() && !GridInventory::Hovered()) {
			return false;
		}

		if (button->IsDown()) {
			OnDown(slot, key, mode);
		}
		return mode == Mode::kBind || block;
	}

	void Update()
	{
		std::scoped_lock lock(Config::Lock());
		const auto&      settings = Config::Get();
		const auto       missedRelease = [](bool& a_down, std::uint32_t a_key) {
			if (a_down && a_key != Keys::kNone && a_key < Keys::kMouseOffset && !KeyboardKeyDown(a_key)) {
				a_down = false;
			}
		};
		for (int i = 0; i < kModifierCount; ++i) {
			missedRelease(modifierDown[i], settings.modifierKeys[i]);
			missedRelease(comboKeyDown[i], settings.modifierComboKeys[i]);
		}
		missedRelease(mainBarKeyDown, settings.mainBarKey);
		missedRelease(mainBarModifierDown, settings.mainBarModifier);
		missedRelease(picking, settings.pickKey);
		// keyboard keys let go while the game had no focus (alt-tab)
		std::erase_if(keysDown, [](std::uint32_t a_key) { return a_key < Keys::kMouseOffset && !KeyboardKeyDown(a_key); });
	}

	void Reset()
	{
		std::scoped_lock lock(Config::Lock());
		slotStates.fill({});
		modifierDown.fill(false);
		comboKeyDown.fill(false);
		comboUsed.fill(false);
		keysDown.clear();
		firstKeysSwallowed.clear();
		switchedBar = -1;
		mainBarOpen = false;
		mainBarKeyDown = false;
		mainBarModifierDown = false;
		mainBarKeyUsed = false;
		menuBarOpen = false;
		menuBarKeyUsed = false;
		picking = false;
		pickedBar = -1;
		pickUseDown = 0;
	}

	bool MainBarOpen()
	{
		const auto& settings = Config::Get();
		if (!settings.mainBarKeyEnabled || settings.mainBarKey == Keys::kNone) {
			return true;
		}
		return settings.mainBarKeyMode == MainBarKeyMode::kHold ? mainBarKeyDown : mainBarOpen;
	}

	bool MenuBarOpen()
	{
		const auto& settings = Config::Get();
		return !settings.menuBarKeyEnabled || settings.menuBarKey == Keys::kNone || menuBarOpen;
	}

	void BeginCapture(std::uint32_t* a_target)
	{
		std::scoped_lock lock(Config::Lock());
		captureTarget = a_target;
	}

	void CancelCapture()
	{
		std::scoped_lock lock(Config::Lock());
		captureTarget = nullptr;
	}

	const std::uint32_t* CaptureTarget()
	{
		return captureTarget;
	}

	Page CurrentPage()
	{
		if (picking) {
			return PickedPage();
		}
		const auto bar = HeldBar().or_else(SwitchedBar);
		// the main bar's place: a weapon bar while its weapon is equipped
		return bar ? static_cast<Page>(static_cast<int>(Page::kModifier1) + *bar) : Bindings::MainPage();
	}

	std::optional<int> PickedSlot()
	{
		return picking ? std::optional{ pickedSlot } : std::nullopt;
	}

	bool PageSwitched()
	{
		return !HeldBar() && SwitchedBar();
	}

	namespace
	{
		float SecondsSince(std::chrono::steady_clock::time_point a_time)
		{
			if (a_time == std::chrono::steady_clock::time_point{}) {
				return std::numeric_limits<float>::max();
			}
			return std::chrono::duration<float>(std::chrono::steady_clock::now() - a_time).count();
		}
	}

	float SinceSlotKey()
	{
		const bool held = std::ranges::any_of(slotStates | std::views::take(kMaxSlots), &SlotState::down);
		return held ? 0.0f : SecondsSince(lastSlotKey);
	}

	float SinceHotbarKey()
	{
		return std::ranges::any_of(slotStates, &SlotState::down) ? 0.0f : SecondsSince(lastHotbarKey);
	}

	bool InBindMenu()
	{
		const auto ui = RE::UI::GetSingleton();
		if (!ui) {
			return false;
		}
		// Favorites menu only with "Bind in the Favorites menu": otherwise its number keys set the game's own hotkeys
		// (Grid Inventory's window also replaces looting / bartering: not a bind menu then, the bar stays hidden there)
		const bool open = ui->IsMenuOpen(RE::MagicMenu::MENU_NAME) || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
		                  (GridInventory::MenuOpen() && !GridInventory::PartnerOpen()) ||
		                  (Config::Get().bindInFavorites && ui->IsMenuOpen(RE::FavoritesMenu::MENU_NAME));
		if (!open) {
			menuBarOpen = false;  // opened with the menu bar key: closed again for the next time
			menuSelection = 0;    // no old selection shown for a frame when a menu opens again
			return false;
		}
		// beast forms that can't cast from the bar (werewolf) don't bind either; a book read from the inventory covers it
		return !TextEntryActive() && !UI::IsBlockingWindowOpen() && !Util::HotbarOffInBeastForm() && !ui->IsMenuOpen(RE::BookMenu::MENU_NAME);
	}

	RE::TESForm* MenuSelection()
	{
		// the HUD asks every frame from the Present hook, where the menu's Flash list can be in the middle of a rebuild
		// (items added while the inventory is open crashed in GFxValue::GetMember): read it in a UI task, show the last result
		if (!selectionQueued.exchange(true)) {
			SKSE::GetTaskInterface()->AddUITask([] {
				const auto form = ReadMenuSelection();
				menuSelection = form ? form->GetFormID() : 0;
				selectionQueued = false;
			});
		}
		const auto id = menuSelection.load();
		return id ? RE::TESForm::LookupByID(id) : nullptr;
	}

	namespace
	{
		RE::TESForm* ReadMenuSelection()
		{
			const auto ui = RE::UI::GetSingleton();
			if (!ui) {
				return nullptr;
			}

			if (GridInventory::MenuOpen()) {
				return GridInventory::Hovered();
			}

			if (const auto menu = ui->GetMenu<RE::MagicMenu>(); menu && menu->uiMovie) {
				// SkyUI (SKSE extended data) puts the form id on the entry, approach from SpellHotbar2 / Wheeler
				RE::GFxValue selection;
				menu->uiMovie->GetVariable(&selection, "_root.Menu_mc.inventoryLists.itemList.selectedEntry.formId");
				if (selection.IsNumber()) {
					return RE::TESForm::LookupByID(static_cast<RE::FormID>(selection.GetNumber()));
				}
				// vanilla menu: the game's own list, indexed by the selected entry
				const auto itemList = menu->GetRuntimeData().itemList;
				const auto item = itemList ? itemList->GetSelectedItem() : nullptr;
				return item ? item->data.baseForm : nullptr;
			}

			if (const auto menu = ui->GetMenu<RE::InventoryMenu>()) {
				const auto itemList = menu->GetRuntimeData().itemList;
				const auto item = itemList ? itemList->GetSelectedItem() : nullptr;
				if (item && item->data.objDesc) {
					return item->data.objDesc->GetObject();
				}
				return nullptr;
			}

			if (const auto menu = ui->GetMenu<RE::FavoritesMenu>()) {
				auto& root = menu->GetRuntimeData().root;
				if (!root.IsDisplayObject() || !root.HasMember("itemList")) {
					return nullptr;
				}
				RE::GFxValue itemList;
				root.GetMember("itemList", &itemList);
				if (!itemList.IsDisplayObject() || !itemList.HasMember("selectedEntry")) {
					return nullptr;
				}
				RE::GFxValue entry;
				itemList.GetMember("selectedEntry", &entry);
				if (entry.IsObject() && entry.HasMember("formId")) {
					RE::GFxValue formId;
					entry.GetMember("formId", &formId);
					if (formId.IsNumber()) {
						return RE::TESForm::LookupByID(static_cast<RE::FormID>(formId.GetNumber()));
					}
				}
				// vanilla menu: entries are in the order of the game's favorites array
				RE::GFxValue index;
				if (itemList.GetMember("selectedIndex", &index) && index.IsNumber()) {
					const auto  idx = static_cast<std::int32_t>(index.GetNumber());
					const auto& favorites = menu->GetRuntimeData().favorites;
					if (idx >= 0 && static_cast<std::uint32_t>(idx) < favorites.size()) {
						return favorites[idx].item;
					}
				}
			}
			return nullptr;
		}
	}
}
