#include "casting/Actions.h"
#include "casting/CastAnim.h"
#include "casting/SpellTiming.h"
#include "core/Bindings.h"
#include "core/Config.h"
#include "core/Hotkeys.h"
#include "ui/Framework.h"
#include "ui/Icons.h"
#include "ui/InventoryIcons.h"
#include "core/Input.h"
#include "core/Keys.h"
#include "core/Lang.h"
#include "ui/UI.h"

namespace UI
{
	namespace
	{
		using Lang::F;
		using Lang::T;

		constexpr const char* kAnchorNames[] = { "Top Left", "Top", "Top Right", "Left", "Center", "Right", "Bottom Left", "Bottom", "Bottom Right" };
		constexpr const char* kVisibilityNames[] = { "Always", "In combat", "Weapons / magic drawn", "In combat or drawn", "Never (only in menus)", "While sneaking",
			"After pressing a hotbar key" };
		constexpr const char* kExtraBarModeNames[] = { "hold", "press", "key combo" };
		constexpr const char* kMainBarModeNames[] = { "press", "key combo", "hold" };  // order of MainBarKeyMode
		constexpr const char* kSlotShapeNames[] = { "Square (Nordic)", "Rounded square", "Circle", "Hexagon", "Diamond" };  // order of SlotShape
		constexpr const char* kCooldownStyleNames[] = { "Shrinks downwards", "Clock sweep" };  // order of CooldownStyle
		constexpr const char* kExtraBarPlaceNames[] = { "Above the main bar", "Below the main bar", "Own position" };  // order of ExtraBarPlace
		constexpr const char* kHandNames[] = { "Hand|Auto", "Hand|Right", "Hand|Left", "Hand|Both" };  // order of Hand
		constexpr const char* kKeyModeNames[] = { "Cast right away", "Equip", "Oblivion style" };       // order of KeyMode
		constexpr const char* kPictureSourceNames[] = { "All", "Spell Hotbar NG", "SpellHotbar2 icon packs" };  // icon picker filter
		constexpr const char* kWeaponKindNames[] = { "One-handed weapons", "Two-handed weapons", "Bows", "Crossbows", "Staves" };  // WeaponKind from kOneHanded
		constexpr const char* kIconStyleNames[] = { "Spell Hotbar icons", "Inventory icons for items", "Inventory icons for everything" };  // order of IconStyle

		// Translated texts of a fixed list (combo items)
		template <std::size_t N>
		std::array<const char*, N> Translated(const char* const (&a_english)[N])
		{
			std::array<const char*, N> out{};
			std::ranges::transform(a_english, out.begin(), T);
			return out;
		}

		// Widest of the texts, for lining up what follows them (translations differ in length)
		float TextWidth(std::initializer_list<std::string_view> a_texts)
		{
			float width = 0.0f;
			for (const auto text : a_texts) {
				width = std::max(width, CalcTextSize(text.data(), text.data() + text.size()).x);
			}
			return width;
		}

		// Translated label with a fixed ImGui id, so the widget keeps its state when the language changes
		std::string Id(const char* a_english, std::string_view a_id)
		{
			return std::format("{}###{}", T(a_english), a_id);
		}

		const ImVec4 kGrey{ 0.6f, 0.6f, 0.6f, 1.0f };
		const ImVec4 kGold{ 1.0f, 0.82f, 0.4f, 1.0f };

		void Changed(bool a_changed)
		{
			if (a_changed) {
				Config::Validate(Config::Get());
				Config::MarkDirty();
			}
		}

		void Help(const char* a_text)
		{
			SameLine();
			TextDisabled("(?)");
			if (IsItemHovered()) {
				SetTooltip("%s", T(a_text));
			}
		}

		// What to press for a key of the settings (also where Hotkey Atlas moved it), "-" for none
		std::string KeyLabel(const std::uint32_t& a_key)
		{
			const auto label = Hotkeys::Label(Config::Get(), a_key);
			return label.empty() ? "-" : label;
		}

		// Button showing a key of the settings; clicking it waits for the next key press (Input stores it
		// and marks the settings dirty)
		void KeyButton(const char* a_id, std::uint32_t* a_key)
		{
			const bool capturing = Input::CaptureTarget() == a_key;
			const auto label = std::format("{}###{}", capturing ? T("Press a key...") : KeyLabel(*a_key), a_id);
			if (Button(label.c_str(), ImVec2{ 130.0f, 0.0f })) {
				if (capturing) {
					Input::CancelCapture();
				} else {
					Input::BeginCapture(a_key);
				}
			}
			if (IsItemHovered()) {
				std::string tip = T("Click, then press any key, mouse button or controller button.\nEsc: cancel    Delete: remove the key");
				if (Hotkeys::MovedInHotkeyAtlas(Config::Get(), *a_key)) {
					tip = std::format("{}\n\n{}", tip, T("Changed in Hotkey Atlas. Picking a key here replaces that change."));
				}
				SetTooltip("%s", tip.c_str());
			}
		}

		void ColorOption(const char* a_label, RGBA& a_color, const char* a_help = nullptr)
		{
			Changed(ColorEdit4(Id(a_label, a_label).c_str(), a_color.data(),
				ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf));
			if (a_help) {
				Help(a_help);
			}
		}

		// modifier pages only exist while their modifier is enabled, weapon bars while they're in the list
		bool PageEnabled(const Settings& a_settings, Page a_page)
		{
			if (IsWeaponBar(a_page)) {
				return Bindings::WeaponBarIndex(a_page) >= 0;
			}
			return a_page == Page::kMain || (IsExtraBar(a_page) && a_settings.modifierEnabled[static_cast<int>(a_page) - static_cast<int>(Page::kModifier1)]);
		}

		void IconImage(RE::TESForm* a_form, float a_size)
		{
			const auto icon = a_form ? Icons::ForForm(a_form) : Icons::Named("BAR_EMPTY");
			const auto texture = icon.texture ? icon.texture : AtlasTexture(icon.atlas);
			if (texture) {
				const auto channel = [&](int a_shift) { return ((icon.rgb >> a_shift) & 0xFF) / 255.0f; };
				Image(texture, ImVec2{ a_size, a_size }, ImVec2{ icon.u0, icon.v0 }, ImVec2{ icon.u1, icon.v1 },
					ImVec4{ channel(16), channel(8), channel(0), 1.0f });
			} else {
				Dummy(ImVec2{ a_size, a_size });
			}
		}

		std::string FormLabel(RE::TESForm* a_form)
		{
			if (!a_form) {
				return {};
			}
			const char* name = a_form->GetName();
			return name && *name ? name : std::format("{:08X}", a_form->GetFormID());
		}

		const char* TypeName(RE::TESForm* a_form)
		{
			switch (a_form->GetFormType()) {
			case RE::FormType::Spell:
				switch (a_form->As<RE::SpellItem>()->GetSpellType()) {
				case RE::MagicSystem::SpellType::kPower:
					return T("Power");
				case RE::MagicSystem::SpellType::kLesserPower:
					return T("Lesser Power");
				case RE::MagicSystem::SpellType::kVoicePower:
					return T("Voice Power");
				default:
					return T("Spell");
				}
			case RE::FormType::Scroll:
				return T("Scroll");
			case RE::FormType::Shout:
				return T("Shout");
			case RE::FormType::AlchemyItem:
				{
					const auto alch = a_form->As<RE::AlchemyItem>();
					return T(alch->IsFood() ? "Food" : alch->IsPoison() ? "Poison" : "Potion");
				}
			case RE::FormType::Weapon:
				return T("Weapon");
			case RE::FormType::Armor:
				return T("Apparel");
			default:
				return T("Item");
			}
		}

		int bindingsPage{ 0 };  // page tab selected on the Bindings page

		// ---- profiles -----------------------------------------------------------------------

		char                                  profileName[128]{ "My Profile" };
		bool                                  saveBindings{ true };
		bool                                  loadBindings{ true };
		int                                   selectedProfile{ -1 };
		std::string                           profileStatus;
		std::vector<Profiles::Entry>          profiles;
		std::chrono::steady_clock::time_point profilesScanned{};

		void LanguageOption()
		{
			SeparatorText(T("Language"));
			const auto  languages = Lang::All();
			const auto& current = Lang::Current();

			std::vector<const char*> names;
			for (const auto& language : languages) {
				names.push_back(language.name);
			}
			int index = static_cast<int>(&current - languages.data());
			SetNextItemWidth(260.0f);
			if (Combo("###language", &index, names.data(), static_cast<int>(names.size()))) {
				Lang::Set(languages[index].id);
				Config::MarkDirty();
				PageNamesOutdated();
			}
			if (!CanRenamePages()) {
				Help("The names of the pages on the left change after you restart the game.");
			}

			// without the right glyphs the framework draws "?" for every letter, so this is also shown in English
			if (const auto glyphs = Lang::Current().glyphs) {
				constexpr auto kGlyphHint = "If you see ? instead of letters: in SKSE Menu Framework open Options > Open Settings and set Character Glyphs to {}.";
				TextWrapped("%s", F(kGlyphHint, glyphs).c_str());
				TextDisabled("%s", std::vformat(kGlyphHint, std::make_format_args(glyphs)).c_str());
			}
		}

		// rescanned every few seconds (files may be added by hand) and after every change
		void RefreshProfiles(bool a_force)
		{
			const auto now = std::chrono::steady_clock::now();
			if (a_force || now - profilesScanned > 2s) {
				profiles = Profiles::List();
				profilesScanned = now;
			}
		}
	}

	namespace
	{
		bool previewMenuPosition{ false };

		// Slot positions: the slot being changed, marked in the settings preview while its widgets are used
		int                                   editedSlot{ 0 };
		std::chrono::steady_clock::time_point editedSlotTime{};

		void PreviewSlotGroup()
		{
			if (IsItemHovered() || IsItemActive()) {
				editedSlotTime = std::chrono::steady_clock::now();
			}
		}

		// The widget just drawn belongs to the in-game position (false) or the menu position (true): while the player
		// points at or drags it, the settings preview shows the bars at that place
		void PreviewGroup(bool a_menu)
		{
			if (IsItemHovered() || IsItemActive()) {
				previewMenuPosition = a_menu;
			}
		}

		// Anchor combo + offset sliders; a_id prefixes the widget ids ("" = the main bar's own ids)
		void PositionOptions(Anchor& a_anchor, float& a_x, float& a_y, std::string_view a_id, bool a_menu)
		{
			const auto anchorNames = Translated(kAnchorNames);
			const auto id = [&](std::string_view a_name) {
				return a_id.empty() ? std::string(a_name) : std::format("{}{}{}", a_id, static_cast<char>(std::toupper(a_name[0])), a_name.substr(1));
			};
			int anchor = static_cast<int>(a_anchor);
			if (Combo(Id("Anchor", id("anchor")).c_str(), &anchor, anchorNames.data(), static_cast<int>(anchorNames.size()))) {
				a_anchor = static_cast<Anchor>(anchor);
				Changed(true);
			}
			PreviewGroup(a_menu);
			Changed(SliderFloat(Id("Offset X", id("offsetX")).c_str(), &a_x, -1920.0f, 1920.0f, "%.0f px"));
			PreviewGroup(a_menu);
			Changed(SliderFloat(Id("Offset Y", id("offsetY")).c_str(), &a_y, -1080.0f, 1080.0f, "%.0f px"));
			PreviewGroup(a_menu);
		}
	}

	bool PreviewMenuPosition()
	{
		return previewMenuPosition;
	}

	int PreviewSlot()
	{
		return std::chrono::steady_clock::now() - editedSlotTime < 300ms ? editedSlot : -1;
	}

	void __stdcall RenderBarPage()
	{
		std::scoped_lock lock(Config::Lock());
		auto&            s = Config::Get();

		TextWrapped("%s", T("The bar is previewed live while this menu is open. Sizes are in pixels at 1080p and scale with your resolution."));
		SeparatorText(T("Size"));
		Changed(SliderInt(Id("Slots", "slots").c_str(), &s.slotCount, 1, kMaxSlots));
		Changed(SliderInt(Id("Columns", "columns").c_str(), &s.columns, 1, kMaxSlots));
		Help("Slots per row. Set it to 1 for a vertical bar.");
		Changed(SliderFloat(Id("Icon size", "iconSize").c_str(), &s.iconSize, 16.0f, 200.0f, "%.0f px"));
		Changed(SliderFloat(Id("Spacing", "spacing").c_str(), &s.spacing, 0.0f, 60.0f, "%.0f px"));

		SeparatorText(T("Position"));
		PositionOptions(s.anchor, s.offsetX, s.offsetY, "", false);
		if (Button(Id("Reset position", "resetPosition").c_str())) {
			s.anchor = Anchor::kBottom;
			s.offsetX = 0.0f;
			s.offsetY = -100.0f;
			Changed(true);
		}
		PreviewGroup(false);

		SeparatorText(T("Slot positions"));
		TextDisabled("%s", T("Move single slots away from their place in the bar. The preview marks the slot you are changing."));
		editedSlot = std::clamp(editedSlot, 0, s.slotCount - 1);
		int slotNumber = editedSlot + 1;
		if (SliderInt(Id("Slot", "slotOffsetSlot").c_str(), &slotNumber, 1, s.slotCount)) {
			editedSlot = std::clamp(slotNumber - 1, 0, s.slotCount - 1);
		}
		PreviewSlotGroup();
		auto& slotOffset = s.slotOffsets[editedSlot];
		Changed(SliderFloat(Id("Offset X", "slotOffsetX").c_str(), &slotOffset[0], -kMaxSlotOffset, kMaxSlotOffset, "%.0f px"));
		PreviewSlotGroup();
		Changed(SliderFloat(Id("Offset Y", "slotOffsetY").c_str(), &slotOffset[1], -kMaxSlotOffset, kMaxSlotOffset, "%.0f px"));
		PreviewSlotGroup();
		if (Button(Id("Reset this slot", "resetSlotOffset").c_str())) {
			slotOffset = { 0.0f, 0.0f };
			Changed(true);
		}
		PreviewSlotGroup();
		SameLine();
		if (Button(Id("Reset all slots", "resetSlotOffsets").c_str())) {
			s.slotOffsets.fill({ 0.0f, 0.0f });
			Changed(true);
		}

		SeparatorText(T("Extra bars on screen"));
		TextWrapped("%s", T("Keep extra bars in view as smaller bars next to the main bar, e.g. to watch your shout cooldowns. "
							"Holding or pressing an extra bar's key brings it to the front and the main bar takes its small place."));
		bool anyExtraBar = false;
		bool anyShown = false;
		for (int i = 0; i < kModifierCount; ++i) {
			if (!s.modifierEnabled[i]) {
				continue;
			}
			anyExtraBar = true;
			const auto label = std::format("{}###extraBarAlwaysShown{}", F("Always show extra bar {} ({})", i + 1, KeyLabel(s.modifierKeys[i])), i);
			Changed(Checkbox(label.c_str(), &s.extraBarAlwaysShown[i]));
			anyShown = anyShown || s.extraBarAlwaysShown[i];
		}
		if (!anyExtraBar) {
			TextDisabled("%s", T("Turn on an extra bar in Bindings > Hotkeys first."));
		} else if (anyShown) {
			float percent = s.extraBarScale * 100.0f;
			if (SliderFloat(Id("Size", "extraBarScale").c_str(), &percent, 30.0f, 100.0f, "%.0f %%")) {
				s.extraBarScale = percent / 100.0f;
				Changed(true);
			}
			const auto placeNames = Translated(kExtraBarPlaceNames);
			int        place = static_cast<int>(s.extraBarPlace);
			if (Combo(Id("Place", "extraBarPlace").c_str(), &place, placeNames.data(), static_cast<int>(placeNames.size()))) {
				s.extraBarPlace = static_cast<ExtraBarPlace>(place);
				Changed(true);
			}
			if (s.extraBarPlace == ExtraBarPlace::kOwnPosition) {
				Indent();
				PositionOptions(s.extraBarAnchor, s.extraBarOffsetX, s.extraBarOffsetY, "extraBar", false);
				Unindent();
			}
		}

		if (s.keyMode == KeyMode::kOblivion) {
			SeparatorText(T("Oblivion style bar"));
			TextDisabled("%s", T("Shows the picked spell, the picked potion and your power. It follows the Show bar setting below."));
			PositionOptions(s.readyAnchor, s.readyOffsetX, s.readyOffsetY, "ready", false);
			Changed(Checkbox(Id("Show power", "readyShowPower").c_str(), &s.readyShowPower));
			Help("A third slot with your current power or shout, labelled with the game's Shout key.");
			Changed(Checkbox(Id("Vertical", "readyVertical").c_str(), &s.readyVertical));
			Changed(Checkbox(Id("Hide the main bar until I pick a spell", "readyHideMainBar").c_str(), &s.readyHideMainBar));
			Help("On: only this small bar stays on screen. The main bar shows up for a moment when you\n"
				 "press a slot key (also when binding in the Magic / Inventory menu).\n"
				 "Off: both bars are shown.");
			if (Button(Id("Reset position", "readyResetPosition").c_str())) {
				const Settings defaults{};
				s.readyAnchor = defaults.readyAnchor;
				s.readyOffsetX = defaults.readyOffsetX;
				s.readyOffsetY = defaults.readyOffsetY;
				Changed(true);
			}
			PreviewGroup(false);
		}

		SeparatorText(T("Visibility"));
		const auto visibilityNames = Translated(kVisibilityNames);
		int        visibility = static_cast<int>(s.visibility);
		if (Combo(Id("Show bar", "visibility").c_str(), &visibility, visibilityNames.data(), static_cast<int>(visibilityNames.size()))) {
			s.visibility = static_cast<Visibility>(visibility);
			Changed(true);
		}
		if (s.visibility == Visibility::kKeyPress) {
			Changed(SliderFloat(Id("Show for", "keyPressShowTime").c_str(), &s.keyPressShowTime, 0.5f, 10.0f, "%.1f s"));
			Help("The bar shows up while you hold a slot key (or the Oblivion style Cast / Potion key)\n"
				 "and while a hotbar spell charges, then stays this long before it fades out.");
		}
		Changed(SliderFloat(Id("Opacity", "opacity").c_str(), &s.opacity, 0.05f, 1.0f, "%.2f"));
		Changed(Checkbox(Id("Fade out of combat", "fadeOutOfCombat").c_str(), &s.fadeOutOfCombat));
		if (s.fadeOutOfCombat) {
			Changed(SliderFloat(Id("Faded opacity", "fadedOpacity").c_str(), &s.fadedOpacity, 0.0f, 1.0f, "%.2f"));
		}
		Changed(Checkbox(Id("Show in magic / inventory / favorites menu", "showInMenus").c_str(), &s.showInMenus));
		if (s.showInMenus) {
			if (Checkbox(Id("Own position in these menus", "menuPosition").c_str(), &s.menuPosition)) {
				if (s.menuPosition) {
					// start from where the bars are now
					s.menuAnchor = s.anchor;
					s.menuOffsetX = s.offsetX;
					s.menuOffsetY = s.offsetY;
					s.menuReadyAnchor = s.readyAnchor;
					s.menuReadyOffsetX = s.readyOffsetX;
					s.menuReadyOffsetY = s.readyOffsetY;
				}
				Changed(true);
			}
			Help("On: in the magic, inventory and favorites menus the bar moves to the place set here,\n"
				 "so it doesn't cover the item list. The preview shows that place while you change it.");
			PreviewGroup(true);
			if (s.menuPosition) {
				Indent();
				PositionOptions(s.menuAnchor, s.menuOffsetX, s.menuOffsetY, "menu", true);
				if (s.keyMode == KeyMode::kOblivion) {
					TextDisabled("%s", T("Oblivion style bar"));
					PositionOptions(s.menuReadyAnchor, s.menuReadyOffsetX, s.menuReadyOffsetY, "menuReady", true);
				}
				Unindent();
			}
		}

		SeparatorText(T("Look"));
		const auto shapeNames = Translated(kSlotShapeNames);
		int        shape = static_cast<int>(s.slotShape);
		if (Combo(Id("Slot shape", "slotShape").c_str(), &shape, shapeNames.data(), static_cast<int>(shapeNames.size()))) {
			s.slotShape = static_cast<SlotShape>(shape);
			Changed(true);
		}
		Help("Square uses the Nordic UI frame. The other shapes cut the pictures to their outline;\n"
			 "Frame and Slot background in Colors color them.");
		const auto cooldownNames = Translated(kCooldownStyleNames);
		int        cooldown = static_cast<int>(s.cooldownStyle);
		if (Combo(Id("Cooldown", "cooldownStyle").c_str(), &cooldown, cooldownNames.data(), static_cast<int>(cooldownNames.size()))) {
			s.cooldownStyle = static_cast<CooldownStyle>(cooldown);
			Changed(true);
		}
		Help("How a slot shows the time until it can be used again: a dark part that shrinks\n"
			 "towards the bottom, or one that sweeps around like a clock.");
		Changed(Checkbox(Id("Show empty slots", "showEmptySlots").c_str(), &s.showEmptySlots));
		Changed(Checkbox(Id("Show key labels", "showKeyLabels").c_str(), &s.showKeyLabels));
		Changed(Checkbox(Id("Show which extra bar is active", "showPageName").c_str(), &s.showPageName));
		Changed(Checkbox(Id("Show cooldown seconds", "showCooldownText").c_str(), &s.showCooldownText));
		Changed(Checkbox(Id("Glow when a cooldown ends", "cooldownReadyGlow").c_str(), &s.cooldownReadyGlow));
		Help("For cooldowns of 2 seconds or more (Spell Timing, shouts, powers),\n"
			 "not the short wait after every cast.");
		Changed(Checkbox(Id("Show item counts", "showItemCount").c_str(), &s.showItemCount));

		SeparatorText(T("Colors"));
		TextDisabled("%s", T("Click a color square to open the picker. The alpha bar sets each color's own transparency."));
		auto& c = s.colors;
		ColorOption("Frame", c.frame, "Tint of the slot border. White keeps the original look.");
		ColorOption("Slot background", c.slotBackground, "Color behind the icons. Black is the original look.");
		ColorOption("Key labels", c.keyLabel);
		ColorOption("Text", c.text, "Item counts, cooldown seconds and the extra bar's key above the bar.");
		ColorOption("Hand marker", c.handMarker, "The L / R / D letter of slots bound to a specific hand.");
		ColorOption("Equipped highlight", c.equipped);
		ColorOption("Cooldown overlay", c.cooldown);
		ColorOption("Cooldown ready glow", c.ready);
		ColorOption("Charge bar", c.chargeBar);
		ColorOption("Channeling glow", c.channeling, "Highlight of a running concentration spell.");
		ColorOption("Not enough magicka", c.noMagicka, "Icon tint when the spell costs more magicka than you have.");
		ColorOption("Picked slot", c.picked, "Frame of the slot picked with slot picking (Bindings > Hotkeys).");
		if (Button(Id("Reset colors", "resetColors").c_str())) {
			c = BarColors{};
			Changed(true);
		}
	}

	namespace
	{
		// "Hotkeys" tab of the Bindings page: which key uses which slot, extra bars (modifiers), game keys
		void HotkeysTab(Settings& s)
		{
			SeparatorText(T("What slot keys do"));
			int mode = static_cast<int>(s.keyMode);
			RadioButton(Id("Cast right away", "modeCast").c_str(), &mode, static_cast<int>(KeyMode::kCast));
			Help("Pressing a slot casts its spell with the casting animation. Nothing gets equipped,\n"
				 "your weapons stay in your hands. Powers and shouts are used right away too.");
			RadioButton(Id("Equip", "modeEquip").c_str(), &mode, static_cast<int>(KeyMode::kEquip));
			Help("Pressing a slot equips its spell or scroll in the slot's hand (right unless you changed it\n"
				 "in the Magic menu). Powers and shouts are equipped to your Shout key.\n"
				 "You then cast them with the game's normal attack / shout buttons.");
			RadioButton(Id("Oblivion style", "modeOblivion").c_str(), &mode, static_cast<int>(KeyMode::kOblivion));
			Help("Pressing a slot picks its spell, then the Cast key casts the picked spell with the\n"
				 "casting animation. Your hands keep their weapons - great with two-handed weapons.\n"
				 "Potions are picked for the Potion key. Powers and shouts are equipped to your Shout key.\n"
				 "Weapons, armor and food always work as usual.");
			if (mode != static_cast<int>(s.keyMode)) {
				s.keyMode = static_cast<KeyMode>(mode);
				Changed(true);
			}
			if (s.keyMode == KeyMode::kOblivion) {
				Indent();
				const float keyColumn = GetCursorPosX() + TextWidth({ T("Cast key"), T("Potion key") }) + GetStyle()->ItemSpacing.x * 2.0f;
				AlignTextToFramePadding();
				Text("%s", T("Cast key"));
				SameLine(keyColumn);
				KeyButton("castKey", &s.castKey);
				Help("Casts the picked spell. Hold it for concentration spells.");
				AlignTextToFramePadding();
				Text("%s", T("Potion key"));
				SameLine(keyColumn);
				KeyButton("potionKey", &s.potionKey);
				Help("Uses the picked potion.");
				TextDisabled("%s", T("The picked spell and potion have their own small bar, see Bar Layout."));
				Unindent();
			}

			SeparatorText(T("Slot keys"));
			TextWrapped("%s", T("Click a slot's button, then press the key you want for it. Keyboard keys, mouse buttons and "
								"controller buttons all work."));
			if (Button(Id("Remove all keys", "removeAllKeys").c_str())) {
				s.slotKeys.fill(0);
				s.slotFirstKeys.fill(0);
				Changed(true);
			}
			Changed(Checkbox(Id("Key combos for slots", "slotCombos").c_str(), &s.slotCombos));
			Help("On: each slot can also have a first key. The slot then works only while you hold that key,\n"
				 "like LT + D-pad up, so a controller gets many more slots. The same key alone can be another slot.\n"
				 "Leave the first key at - for a slot that uses its key alone.\n"
				 "The first key also reaches the game, unless \"Slot keys only use the hotbar\" is on.");

			// with combos each cell is "Slot 1  [first key] + [key]": fewer per row
			if (BeginTable("##slotkeys", s.slotCombos ? 2 : 4, ImGuiTableFlags_SizingFixedFit)) {
				for (int i = 0; i < s.slotCount; ++i) {
					TableNextColumn();
					AlignTextToFramePadding();
					Text("%s", F("Slot {}", i + 1).c_str());
					SameLine();
					if (s.slotCombos) {
						KeyButton(std::format("slotFirst{}", i).c_str(), &s.slotFirstKeys[i]);
						SameLine();
						AlignTextToFramePadding();
						Text("+");
						SameLine();
					}
					KeyButton(std::format("slot{}", i).c_str(), &s.slotKeys[i]);
				}
				EndTable();
			}
			TextDisabled("%s", F("Your bar has {} slots. You can change that in Bar Layout.", s.slotCount).c_str());

			SeparatorText(T("Main bar key"));
			Changed(Checkbox(Id("Open the bar with a key", "mainBarKeyEnabled").c_str(), &s.mainBarKeyEnabled));
			Help("On: the bar stays hidden and the slot keys do what Skyrim normally does with them\n"
				 "until you open the bar with this key.\n"
				 "Binding in the Magic / Inventory menu works the same as always.\n"
				 "In Oblivion style the Cast and Potion keys keep working while the bar is closed.");
			if (s.mainBarKeyEnabled) {
				Indent();
				const auto mainModeNames = Translated(kMainBarModeNames);
				int        mainMode = static_cast<int>(s.mainBarKeyMode);
				SetNextItemWidth(TextWidth({ mainModeNames[0], mainModeNames[1], mainModeNames[2] }) + GetFrameHeight() +
								 GetStyle()->FramePadding.x * 2.0f);
				if (Combo("##mainBarMode", &mainMode, mainModeNames.data(), static_cast<int>(mainModeNames.size()))) {
					s.mainBarKeyMode = static_cast<MainBarKeyMode>(mainMode);
					Changed(true);
				}
				SameLine();
				if (s.mainBarKeyMode == MainBarKeyMode::kCombo) {
					KeyButton("mainBarModifier", &s.mainBarModifier);
					SameLine();
					AlignTextToFramePadding();
					Text("+");
					SameLine();
				}
				KeyButton("mainBarKey", &s.mainBarKey);
				Help("press: one press of the key opens the bar, the next press closes it.\n"
					 "key combo: the same, but only while you hold the first key, like Shift + H.\n"
					 "hold: the bar is open while you hold the key, like holding Shift to use Shift + 1.\n"
					 "The held key also keeps working in the game.");
				Unindent();
			}

			SeparatorText(T("Bar in menus"));
			Changed(Checkbox(Id("Open the bar in menus with a key", "menuBarKeyEnabled").c_str(), &s.menuBarKeyEnabled));
			Help("On: in the Inventory, Magic and Favorites menus the bar starts closed and the slot keys\n"
				 "do what the menu (or another mod) does with them. Press this key there to show the bar,\n"
				 "then press a slot key to put the selected item on it. Press the key again to close the bar.\n"
				 "It is closed again every time you open the menu.");
			if (s.menuBarKeyEnabled) {
				SameLine();
				KeyButton("menuBarKey", &s.menuBarKey);
			}

			SeparatorText(T("Extra bars"));
			TextWrapped("%s", T("Hold a key to switch to another set of spells, like Shift + 1 instead of 1. "
								"Each extra bar you turn on gets its own tab."));
			const auto  modeNames = Translated(kExtraBarModeNames);
			const float modeColumn = GetCursorPosX() + GetFrameHeight() + GetStyle()->ItemInnerSpacing.x +
			                         TextWidth({ F("Extra bar {}", kModifierCount) }) + GetStyle()->ItemSpacing.x * 2.0f;
			const float modeWidth = TextWidth({ modeNames[0], modeNames[1], modeNames[2] }) + GetFrameHeight() + GetStyle()->FramePadding.x * 2.0f;
			for (int i = 0; i < kModifierCount; ++i) {
				PushID(i);
				Changed(Checkbox(std::format("{}###enabled", F("Extra bar {}", i + 1)).c_str(), &s.modifierEnabled[i]));
				SameLine(modeColumn);
				int barMode = !s.modifierToggle[i] ? 0 : s.modifierCombo[i] ? 2 : 1;
				SetNextItemWidth(modeWidth);
				if (Combo("##mode", &barMode, modeNames.data(), static_cast<int>(modeNames.size()))) {
					s.modifierToggle[i] = barMode >= 1;
					s.modifierCombo[i] = barMode == 2;
					Changed(true);
				}
				SameLine();
				if (barMode == 2) {
					KeyButton("comboFirst", &s.modifierComboKeys[i]);
					SameLine();
					AlignTextToFramePadding();
					Text("+");
					SameLine();
				}
				KeyButton("mod", &s.modifierKeys[i]);
				if (i == 0) {
					Help("hold: the extra bar is used while you hold its key.\n"
						 "press: one press switches to the extra bar, the next press goes back to the main bar.\n"
						 "key combo: the same as press, but only while you hold the first key, like LB + D-pad left\n"
						 "on a controller. Without the first key, the second key works as always (a slot key, or the game's).\n"
						 "Another extra bar's key switches straight to that bar.");
				}
				PopID();
			}

			SeparatorText(T("Slot picking"));
			Changed(Checkbox(Id("Pick slots with a held key", "pickEnabled").c_str(), &s.pickEnabled));
			Help("For controllers: hold the key, move along the bar with previous / next slot, and use the picked\n"
				 "slot with the use key. Previous / next bar switch between the main bar and the extra bars that are on.\n"
				 "While the key is held these keys only pick (the slot keys and the game don't get them);\n"
				 "let go and they work as always. The hold key itself never reaches the game.\n"
				 "The bar shows up while you hold the key.");
			if (s.pickEnabled) {
				Indent();
				const std::pair<const char*, std::uint32_t*> pickKeys[]{
					{ "Hold", &s.pickKey },
					{ "Previous slot", &s.pickPrevKey },
					{ "Next slot", &s.pickNextKey },
					{ "Use", &s.pickUseKey },
					{ "Previous bar", &s.pickPrevBarKey },
					{ "Next bar", &s.pickNextBarKey },
				};
				const float labelWidth = TextWidth({ T("Hold"), T("Previous slot"), T("Next slot"), T("Use"), T("Previous bar"), T("Next bar") }) +
				                         GetStyle()->ItemSpacing.x;
				for (const auto& [label, key] : pickKeys) {
					const float x = GetCursorPosX();
					AlignTextToFramePadding();
					Text("%s", T(label));
					SameLine(x + labelWidth);
					KeyButton(label, key);
				}
				Unindent();
			}

			SeparatorText(T("Game controls"));
			Changed(Checkbox(Id("Slot keys only work while sneaking", "onlyWhileSneaking").c_str(), &s.onlyWhileSneaking));
			Help("On: the bar only reacts while you sneak. Standing up, the keys do what Skyrim normally does\n"
				 "with them. Tip: Bar Layout > Show bar > While sneaking hides the bar until you crouch.");
			Changed(Checkbox(Id("Aim spells at the crosshair", "aimAtCrosshair").c_str(), &s.aimAtCrosshair));
			Help("On: aimed spells fly to what's under the crosshair, and in third person your character turns\n"
				 "to face where the camera looks while casting.\n"
				 "Off: they fly where your character faces, or at the enemy you're fighting.");
			Changed(Checkbox(Id("Each shout has its own cooldown", "individualShoutCooldowns").c_str(), &s.individualShoutCooldowns));
			Help("On: a shout only puts itself on cooldown, so you can use your other shouts right away.\n"
				 "Each shout slot shows its own cooldown, and it carries over when you save and load.\n"
				 "Off: one cooldown for all shouts, like the base game.");
			Changed(Checkbox(Id("Cast during weapon attacks", "castDuringAttacks").c_str(), &s.castDuringAttacks));
			Help("On: a spell, scroll, power or shout cast right away from the bar can be used during a weapon\n"
				 "attack (swing, power attack, bash) and takes over from it, like the game's Shout key does,\n"
				 "so you can cancel attacks with it.\n"
				 "Off: the bar's magic can't be used while you attack.");
			Changed(Checkbox(Id("Bind in the Favorites menu", "bindInFavorites").c_str(), &s.bindInFavorites));
			Help("On: in the Favorites menu, pressing a slot key puts the selected favorite on the bar,\n"
				 "like in the Magic and Inventory menus.\n"
				 "Off: the Favorites menu works like in the base game: number keys set its own hotkeys, and the bar\n"
				 "isn't shown there. Tip: give the bar other slot keys, or turn off \"Slot keys only use the hotbar\",\n"
				 "so those hotkeys also work in game.");
			Changed(Checkbox(Id("Unfavoriting removes it from the bar", "unfavoriteRemoves").c_str(), &s.unfavoriteRemoves));
			Help("On: when you unfavorite a spell, item, power or shout that's on the bar, it's taken off the bar,\n"
				 "like a favorites hotkey in the base game.\n"
				 "Off: the bar keeps it until you clear the slot yourself.");
			Changed(Checkbox(Id("Gear sets in slots", "gearSets").c_str(), &s.gearSets));
			Help("On: putting a weapon or armor on a slot that already has one adds it to that slot instead of\n"
				 "replacing it: up to 2 one-handed weapons (the first goes in the right hand, the second in the left)\n"
				 "or up to 4 armor pieces. Putting the same item there again takes it out of the set.\n"
				 "A one-handed weapon you have 2 of can go in both hands: on a slot with it in the left hand, put it there once more.\n"
				 "The slot key then equips the whole set, or takes it off when all of it is worn.\n"
				 "Off: a new item replaces what's on the slot.");
			Changed(Checkbox(Id("Slot keys only use the hotbar", "blockGameInput").c_str(), &s.blockGameInput));
			Help("On: pressing a slot key only uses that slot.\n"
				 "Off: the key also does what Skyrim normally does with it (for example 1 - 8 also use your favorites).\n"
				 "Extra bar keys always keep working in the game.");
		}

		constexpr int kHotkeysTab = -1;  // bindingsPage value of the Hotkeys tab

		std::string PageTabLabel(const Settings& a_settings, Page a_page)
		{
			if (a_page == Page::kMain) {
				return T("Main bar");
			}
			if (const auto weaponBar = Bindings::WeaponBarIndex(a_page); weaponBar >= 0) {
				return WeaponBarName(Bindings::WeaponBars()[weaponBar]);
			}
			const int bar = static_cast<int>(a_page) - static_cast<int>(Page::kModifier1);
			const auto key = Hotkeys::ExtraBarLabel(a_settings, bar);
			return a_settings.modifierToggle[bar] ? F("Press {}", key.empty() ? "-" : key) : F("Hold {}", key.empty() ? "-" : key);
		}
	}

	void __stdcall RenderBindingsPage()
	{
		std::scoped_lock lock(Config::Lock());
		auto&            s = Config::Get();

		if (bindingsPage != kHotkeysTab && !PageEnabled(s, static_cast<Page>(bindingsPage))) {
			bindingsPage = static_cast<int>(Page::kMain);
		}
		if (BeginTabBar("##pages")) {
			for (int p = 0; p < kPageCount; ++p) {
				const auto page = static_cast<Page>(p);
				if (!PageEnabled(s, page)) {
					continue;
				}
				if (BeginTabItem(std::format("{}###page{}", PageTabLabel(s, page), p).c_str())) {
					bindingsPage = p;
					EndTabItem();
				}
			}
			// the weapon bars of the Specific Hotbar page
			for (int i = 0; i < static_cast<int>(Bindings::WeaponBars().size()); ++i) {
				const auto page = Bindings::WeaponBarPage(i);
				if (BeginTabItem(std::format("{}###page{}", PageTabLabel(s, page), static_cast<int>(page)).c_str())) {
					bindingsPage = static_cast<int>(page);
					EndTabItem();
				}
			}
			if (BeginTabItem(Id("Hotkeys", "hotkeys").c_str())) {
				bindingsPage = kHotkeysTab;
				EndTabItem();
			}
			EndTabBar();
		}

		if (bindingsPage == kHotkeysTab) {
			HotkeysTab(s);
			return;
		}

		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			TextWrapped("%s", T("Load a save to see what's on your bar."));
			return;
		}

		TextWrapped("%s", T("To put something on the bar: open the Magic menu (or Inventory / Favorites), select a spell or item "
							"and press a slot key. Hold an extra bar's key at the same time to put it on that bar. "
							"Press the key again on the same spell to change its hand: right, left (L), both hands (D). "
							"Other items are removed that way. Clear removes anything."));
		Spacing();

		const auto page = static_cast<Page>(bindingsPage);
		if (const auto weaponBar = Bindings::WeaponBarIndex(page); weaponBar >= 0) {
			TextColored(kGold, "%s", F("Used instead of the main bar while this is in your hand: {}", WeaponBarName(Bindings::WeaponBars()[weaponBar])).c_str());
			Spacing();
		}
		const float iconSize = GetFrameHeight() * 1.3f;
		const auto  handNames = Translated(kHandNames);
		const float handWidth = TextWidth({ handNames[0], handNames[1], handNames[2], handNames[3] }) + GetFrameHeight() +
		                        GetStyle()->FramePadding.x * 2.0f;
		// order of SlotMode; "Default" names the mode it follows
		const auto  defaultMode = F("Default ({})", T(kKeyModeNames[static_cast<int>(s.keyMode)]));
		const char* modeNames[] = { defaultMode.c_str(), T(kKeyModeNames[0]), T(kKeyModeNames[1]) };
		const float modeWidth = TextWidth({ modeNames[0], modeNames[1], modeNames[2] }) + GetFrameHeight() + GetStyle()->FramePadding.x * 2.0f;
		if (BeginTable("##bindings", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
			TableSetupColumn(T("Slot"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
			TableSetupColumn(T("Key"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
			TableSetupColumn(T("Spell / item"), ImGuiTableColumnFlags_WidthStretch, 0.0f);
			TableSetupColumn(T("Hand"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
			TableSetupColumn(T("On key press"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
			TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 0.0f);
			TableHeadersRow();

			for (int slot = 0; slot < s.slotCount; ++slot) {
				PushID(slot);
				TableNextRow();
				const auto form = Bindings::GetForm(page, slot);

				TableNextColumn();
				AlignTextToFramePadding();
				Text("%d", slot + 1);
				TableNextColumn();
				AlignTextToFramePadding();
				const auto slotKey = Hotkeys::SlotLabel(s, slot);
				Text("%s", slotKey.empty() ? "-" : slotKey.c_str());

				TableNextColumn();
				IconImage(form, iconSize);
				SameLine();
				AlignTextToFramePadding();
				auto&      binding = Bindings::Get(page, slot);
				const bool gearSet = form && binding.IsGearSet();
				const auto items = gearSet ? Bindings::ItemForms(binding) : std::vector<RE::TESForm*>{};
				if (gearSet) {
					std::string names;
					for (const auto item : items) {
						names += (names.empty() ? "" : " + ") + FormLabel(item);
					}
					Text("%s", names.c_str());
					SameLine();
					TextColored(kGrey, "%s", T("Gear set"));
				} else if (form) {
					Text("%s", FormLabel(form).c_str());
					SameLine();
					TextColored(kGrey, "%s", TypeName(form));
				} else {
					TextDisabled("%s", T("empty"));
				}

				// same choices as pressing the slot key again in the Magic menu (weapons: no "both"). A gear set's
				// weapons: one hand each, in the order of their names; picking a hand for one gives the other the other.
				TableNextColumn();
				if (gearSet && form->Is(RE::FormType::Weapon)) {
					const char* sides[] = { handNames[static_cast<int>(Hand::kRight)], handNames[static_cast<int>(Hand::kLeft)] };
					for (std::size_t i = 0; i < items.size(); ++i) {
						const bool swapped = binding.hand == Hand::kLeft;
						int        side = (i > 0) != swapped ? 1 : 0;
						PushID(static_cast<int>(i));
						if (i > 0) {
							SameLine();
						}
						SetNextItemWidth(handWidth);
						if (Combo("##weaponHand", &side, sides, 2)) {
							// the first weapon goes left = swapped
							binding.hand = ((side == 1) != (i > 0)) ? Hand::kLeft : Hand::kAuto;
						}
						if (IsItemHovered()) {
							SetTooltip("%s", FormLabel(items[i]).c_str());
						}
						PopID();
					}
				} else if (form && Bindings::UsesHand(form)) {
					int       hand = static_cast<int>(binding.hand);
					const int count = form->Is(RE::FormType::Weapon) ? 3 : 4;
					SetNextItemWidth(handWidth);
					if (Combo("##hand", &hand, handNames.data(), count)) {
						binding.hand = static_cast<Hand>(hand);
					}
				}

				TableNextColumn();
				if (form && Bindings::UsesMode(form)) {
					int mode = static_cast<int>(binding.mode);
					SetNextItemWidth(modeWidth);
					if (Combo("##mode", &mode, modeNames, static_cast<int>(std::size(modeNames)))) {
						binding.mode = static_cast<SlotMode>(mode);
					}
				}

				TableNextColumn();
				if (form && SmallButton(Id("Clear", "clear").c_str())) {
					Bindings::Clear(page, slot);
				}
				PopID();
			}
			EndTable();
		}
		TextDisabled("%s", T("On key press: what the slot key does with that spell, power or shout. Default follows Hotkeys > What slot keys do."));
		Spacing();
		if (Button(Id("Clear this bar", "clearBar").c_str())) {
			for (int slot = 0; slot < kMaxSlots; ++slot) {
				Bindings::Clear(page, slot);
			}
		}
		Help("What's on your bar is saved with your save game. Use Profiles to copy it to another character.");
	}

	namespace
	{
		// ---- icons --------------------------------------------------------------------------

		char                                  formSearch[128]{};
		char                                  iconSearch[128]{};
		bool                                  onlyWithoutIcon{ true };
		RE::FormID                            iconTarget{ 0 };  // form whose icon is being picked, 0 = none
		std::vector<RE::FormID>               iconForms;        // the player's spells, powers, shouts and what's on the bar
		std::chrono::steady_clock::time_point iconFormsScanned{};
		int                                   iconSource{ 0 };  // order of kPictureSourceNames
		std::vector<int>                      iconMatches;  // Icons::Choices() indices matching iconSearch and iconSource
		std::string                           iconMatchesFor{ "\x01" };
		int                                   iconMatchesSource{ -1 };

		bool Contains(std::string_view a_text, std::string_view a_part)
		{
			const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
			return a_part.empty() || !std::ranges::search(a_text, a_part, {}, lower, lower).empty();
		}

		// rescanned every few seconds: spells are learned while the menu isn't open
		void RefreshIconForms()
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - iconFormsScanned < 2s) {
				return;
			}
			iconFormsScanned = now;

			std::vector<RE::TESForm*> forms;
			const auto add = [&](RE::TESForm* a_form) {
				if (a_form && std::ranges::find(forms, a_form) == forms.end()) {
					forms.push_back(a_form);
				}
			};
			const auto addList = [&](RE::TESSpellList::SpellData* a_list) {
				if (!a_list) {
					return;
				}
				for (std::uint32_t i = 0; a_list->spells && i < a_list->numSpells; ++i) {
					add(a_list->spells[i]);
				}
				for (std::uint32_t i = 0; a_list->shouts && i < a_list->numShouts; ++i) {
					add(a_list->shouts[i]);
				}
			};
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (const auto base = player->GetActorBase()) {
				addList(base->actorEffects);
			}
			if (const auto race = player->GetRace()) {
				addList(race->actorEffects);
			}
			for (const auto spell : player->GetActorRuntimeData().addedSpells) {
				add(spell);
			}
			std::erase_if(forms, [](RE::TESForm* a_form) { return !Bindings::IsBindable(a_form); });  // abilities, diseases...
			for (const auto page : Bindings::AllPages()) {
				for (int slot = 0; slot < kMaxSlots; ++slot) {
					add(Bindings::GetForm(page, slot));
				}
			}
			add(Bindings::GetForm(Page::kMain, kReadySpellSlot));
			add(Bindings::GetForm(Page::kMain, kReadyPotionSlot));

			std::ranges::sort(forms, {}, [](RE::TESForm* a_form) { return FormLabel(a_form); });
			iconForms.clear();
			std::ranges::transform(forms, std::back_inserter(iconForms), &RE::TESForm::GetFormID);
		}

		// The icon grid only draws the rows in view: with spell packs there are well over a thousand pictures
		void IconGrid(RE::TESForm* a_form)
		{
			const auto& choices = Icons::Choices();
			if (iconMatchesFor != iconSearch || iconMatchesSource != iconSource) {
				iconMatchesFor = iconSearch;
				iconMatchesSource = iconSource;
				iconMatches.clear();
				for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
					const bool source = iconSource == 0 || (iconSource == 2) == choices[i].spellHotbar2;
					if (source && (Contains(choices[i].name, iconSearch) || Contains(choices[i].group, iconSearch))) {
						iconMatches.push_back(i);
					}
				}
			}
			if (iconMatches.empty()) {
				TextDisabled("%s", T("Nothing found."));
				return;
			}

			const auto  style = GetStyle();
			const float size = GetFrameHeight() * 2.0f;
			const float cell = size + style->FramePadding.x * 2.0f + style->ItemSpacing.x;
			const int   columns = std::max(1, static_cast<int>((GetContentRegionAvail().x + style->ItemSpacing.x) / cell));
			const int   rows = (static_cast<int>(iconMatches.size()) + columns - 1) / columns;
			const auto  current = Icons::CustomKey(a_form);

			const auto clipper = ImGuiListClipperManager::Create();
			ImGuiListClipperManager::Begin(clipper, rows, size + style->FramePadding.y * 2.0f + style->ItemSpacing.y);
			while (ImGuiListClipperManager::Step(clipper)) {
				for (int row = clipper->DisplayStart; row < clipper->DisplayEnd; ++row) {
					for (int column = 0; column < columns; ++column) {
						const auto index = static_cast<std::size_t>(row * columns + column);
						if (index >= iconMatches.size()) {
							break;
						}
						const auto& choice = choices[iconMatches[index]];
						if (column > 0) {
							SameLine();
						}
						PushID(iconMatches[index]);
						const auto texture = AtlasTexture(choice.icon.atlas);
						const auto background = choice.key == current ? ImVec4{ kGold.x, kGold.y, kGold.z, 0.5f } : ImVec4{ 0, 0, 0, 0 };
						if (!texture) {
							Dummy(ImVec2{ size + style->FramePadding.x * 2.0f, size + style->FramePadding.y * 2.0f });
						} else if (ImageButton("##pick", texture, ImVec2{ size, size }, ImVec2{ choice.icon.u0, choice.icon.v0 },
									   ImVec2{ choice.icon.u1, choice.icon.v1 }, background)) {
							Icons::SetCustom(a_form, choice.key);
						}
						if (IsItemHovered()) {
							SetTooltip("%s\n%s", choice.name.c_str(), choice.group.c_str());
						}
						PopID();
					}
				}
			}
			ImGuiListClipperManager::End(clipper);
			ImGuiListClipperManager::Destroy(clipper);
		}
	}

	void __stdcall RenderIconsPage()
	{
		std::scoped_lock lock(Config::Lock());

		TextWrapped("%s", T("Pick the picture a spell, power, shout or item shows on the bar. Your choices count for every character."));

		auto&      s = Config::Get();
		const auto styleNames = Translated(kIconStyleNames);
		int        style = static_cast<int>(s.iconStyle);
		SetNextItemWidth(TextWidth({ styleNames[0], styleNames[1], styleNames[2] }) + GetFrameHeight() + GetStyle()->FramePadding.x * 2.0f);
		if (Combo(Id("Icon style", "iconStyle").c_str(), &style, styleNames.data(), static_cast<int>(styleNames.size()))) {
			s.iconStyle = static_cast<IconStyle>(style);
			Changed(true);
		}
		Help("Inventory icons are the ones SkyUI shows in your inventory, favorites and magic menu\n"
			 "(also those of an icon replacer you have installed, and the icons of mods for\n"
			 "Inventory Interface Information Injector (I4) like KIT).\n"
			 "Items: weapons, armor, ammo, torches, potions and food. Spells, scrolls, powers and shouts keep their icons.\n"
			 "Everything: spells, scrolls, powers and shouts get SkyUI's icons too.\n"
			 "An icon you pick below is always used.");
		if (s.iconStyle != IconStyle::kOwn && InventoryIcons::MoviePath().empty()) {
			TextColored(kGold, "%s", T("SkyUI is not installed, so the bar keeps its own icons."));
		} else if (s.iconStyle != IconStyle::kOwn && InventoryIcons::RuleCount() > 0) {
			TextDisabled("%s", F("Uses {} icon rules of Inventory Interface Information Injector mods.", InventoryIcons::RuleCount()).c_str());
		}

		Changed(Checkbox(Id("Use SpellHotbar2 icon packs", "spellHotbar2Icons").c_str(), &s.spellHotbar2Icons));
		Help("Icon packs made for SpellHotbar2 (like SpellHotbar2 - Icon Packs Hub) keep their pictures\n"
			 "in Data\\SKSE\\Plugins\\SpellHotbar\\images.\n"
			 "On: a spell, power or shout one of these packs has a picture for shows that picture on the bar.\n"
			 "Off: the bar's own icons. Either way, Change below lets you pick any of their pictures.");

		Changed(Checkbox(Id("Show these icons in the Magic menu", "magicMenuIcons").c_str(), &s.magicMenuIcons));
		Help("Like SpellHotbar2: spells, powers and shouts that have a picture of their own here\n"
			 "(the one you picked, an icon pack's or the bar's) show it in the Magic menu instead of SkyUI's icon.\n"
			 "The others keep SkyUI's icons. Needs SkyUI; works together with Inventory Interface Information Injector.");
		if (s.magicMenuIcons && InventoryIcons::MoviePath().empty()) {
			TextColored(kGold, "%s", T("SkyUI is not installed, so the Magic menu keeps its icons."));
		}
		const bool packPictures = std::ranges::any_of(Icons::Choices(), [](const Icons::Choice& a_choice) { return a_choice.spellHotbar2; });
		if (const auto count = Icons::SpellHotbar2IconCount(); count > 0) {
			TextDisabled("%s", F("{} spells, powers and shouts have a picture in a SpellHotbar2 icon pack.", count).c_str());
		} else if (!packPictures) {
			TextDisabled("%s", T("No SpellHotbar2 icon packs found."));
		}
		if (packPictures) {
			TextDisabled("%s", T("To give any spell one of their pictures: Change, then Pictures: SpellHotbar2 icon packs."));
		}
		Spacing();

		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			TextWrapped("%s", T("Load a save to see your spells."));
			return;
		}
		RefreshIconForms();
		Spacing();

		SetNextItemWidth(260.0f);
		InputTextWithHint("##formSearch", T("Search"), formSearch, sizeof(formSearch));
		SameLine();
		Checkbox(Id("Only ones without their own icon", "onlyWithoutIcon").c_str(), &onlyWithoutIcon);
		Help("Spells from other mods often have no icon of their own. The bar then shows a general one for their school.\n"
			 "Off: everything you know or have on the bar, so you can change any icon.");

		auto        target = iconTarget ? RE::TESForm::LookupByID(iconTarget) : nullptr;
		const float iconSize = GetFrameHeight() * 1.3f;
		if (BeginChild("##iconForms", ImVec2{ 0.0f, target ? GetContentRegionAvail().y * 0.4f : 0.0f }, ImGuiChildFlags_Border)) {
			int shown = 0;
			if (BeginTable("##forms", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
				TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 0.0f);
				TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 0.0f);
				for (const auto id : iconForms) {
					const auto form = RE::TESForm::LookupByID(id);
					const auto custom = form ? Icons::CustomKey(form) : std::string{};
					if (!form || (onlyWithoutIcon && Icons::HasOwnIcon(form) && custom.empty()) || !Contains(FormLabel(form), formSearch)) {
						continue;
					}
					++shown;
					PushID(static_cast<int>(id));
					TableNextRow();
					if (form == target) {
						TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(255, 210, 100, 60));
					}
					TableNextColumn();
					IconImage(form, iconSize);
					SameLine();
					AlignTextToFramePadding();
					Text("%s", FormLabel(form).c_str());
					SameLine();
					TextColored(kGrey, "%s", TypeName(form));
					if (!custom.empty()) {
						SameLine();
						TextColored(kGold, "%s", T("your pick"));
					}
					TableNextColumn();
					if (SmallButton(Id("Change", "change").c_str())) {
						iconTarget = id;
					}
					if (!custom.empty()) {
						SameLine();
						if (SmallButton(Id("Reset", "reset").c_str())) {
							Icons::SetCustom(form, {});
						}
					}
					PopID();
				}
				EndTable();
			}
			if (shown == 0) {
				TextDisabled("%s", T("Nothing found."));
			}
		}
		EndChild();

		target = iconTarget ? RE::TESForm::LookupByID(iconTarget) : nullptr;
		if (!target) {
			return;
		}
		SeparatorText(F("Icon for {}", FormLabel(target)).c_str());
		IconImage(target, iconSize);
		SameLine();
		AlignTextToFramePadding();
		TextDisabled("%s", T("Click an icon to use it."));
		SameLine();
		SetNextItemWidth(220.0f);
		InputTextWithHint("##iconSearch", T("Search"), iconSearch, sizeof(iconSearch));
		SameLine();
		const auto sourceNames = Translated(kPictureSourceNames);
		SetNextItemWidth(TextWidth({ sourceNames[0], sourceNames[1], sourceNames[2] }) + GetFrameHeight() + GetStyle()->FramePadding.x * 2.0f);
		Combo(Id("Pictures", "iconSource").c_str(), &iconSource, sourceNames.data(), static_cast<int>(sourceNames.size()));
		Help("SpellHotbar2 icon packs: the pictures of the packs you installed from\n"
			 "SpellHotbar2 - Icon Packs Hub (its installer only offers the packs for mods you have).\n"
			 "Hover a picture to see its name and the pack it comes from.");
		SameLine();
		if (Button(Id("Done", "done").c_str())) {
			iconTarget = 0;
			return;
		}
		if (BeginChild("##iconGrid", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Border)) {
			IconGrid(target);
		}
		EndChild();
	}

	namespace
	{
		// ---- spell timing -------------------------------------------------------------------

		char timingSearch[128]{};
		bool onlyChangedTiming{ false };
		bool onlyOnBarTiming{ false };

		// everything on the bar: all bars incl. the extra bars and the Oblivion style cast key
		std::unordered_set<RE::FormID> FormsOnBar()
		{
			std::unordered_set<RE::FormID> out;
			for (const auto page : Bindings::AllPages()) {
				for (int slot = 0; slot < kMaxSlots; ++slot) {
					if (const auto form = Bindings::GetForm(page, slot)) {
						out.insert(form->GetFormID());
					}
				}
			}
			if (const auto form = Bindings::GetForm(Page::kMain, kReadySpellSlot)) {
				out.insert(form->GetFormID());
			}
			return out;
		}

		// what a cast from the bar takes without a change: the spell's charge time (at least the casting animation's)
		float OwnCastTime(RE::TESForm* a_form)
		{
			const auto  item = a_form->As<RE::MagicItem>();
			const float charge = item ? std::max(0.0f, item->GetChargeTime()) : 0.0f;
			return CastAnim::Available() ? std::max(charge, SpellTiming::kMinCastTime) : charge;
		}

		// A slider for one of a spell's times: changes it while dragged, saves the file when let go
		void TimingSlider(RE::TESForm* a_form, SpellTiming::Timing a_timing, float SpellTiming::Timing::*a_field, float a_shown, float a_min,
			float a_max, const char* a_id, const char* a_format)
		{
			float value = a_shown;
			SetNextItemWidth(170.0f);
			const bool changed = SliderFloat(a_id, &value, a_min, a_max, a_format, ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
			const bool done = IsItemDeactivatedAfterEdit();
			if (changed || done) {
				a_timing.*a_field = value;
				SpellTiming::Set(a_form, a_timing, done);
			}
		}
	}

	void __stdcall RenderSpellTimingPage()
	{
		std::scoped_lock lock(Config::Lock());

		TextWrapped("%s", T("Change how long a spell or scroll takes to cast from the bar, and give it a cooldown. Your changes count for every character."));
		Help("Cast time: from pressing the key until the spell goes off (fire and forget spells and scrolls;\n"
			 "concentration spells cast while the key is held). Shortest: 0.25 s, the casting animation.\n"
			 "Cooldown: after a cast from the bar, the spell can't be cast from it again for that long\n"
			 "(concentration spells: after you let go). The slot shows the time left.\n"
			 "Both only change casts from the bar. Equip mode and the vampire lord's or lich's hands\n"
			 "keep the spell's own cast time (the cooldown still counts).\n"
			 "Ctrl + click a slider to type a number.");

		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			TextWrapped("%s", T("Load a save to see your spells."));
			return;
		}
		RefreshIconForms();
		Spacing();

		SetNextItemWidth(260.0f);
		InputTextWithHint("##timingSearch", T("Search"), timingSearch, sizeof(timingSearch));
		SameLine();
		Checkbox(Id("Only changed ones", "onlyChangedTiming").c_str(), &onlyChangedTiming);
		SameLine();
		Checkbox(Id("Only ones on the bar", "onlyOnBarTiming").c_str(), &onlyOnBarTiming);
		const auto onBar = onlyOnBarTiming ? FormsOnBar() : std::unordered_set<RE::FormID>{};

		const float iconSize = GetFrameHeight() * 1.3f;
		if (BeginChild("##timingForms", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Border)) {
			int shown = 0;
			if (BeginTable("##timing", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
				TableSetupColumn(T("Spell / scroll"), ImGuiTableColumnFlags_WidthStretch, 0.0f);
				TableSetupColumn(T("Cast time"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
				TableSetupColumn(T("Cooldown"), ImGuiTableColumnFlags_WidthFixed, 0.0f);
				TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 0.0f);
				TableHeadersRow();
				const auto ownText = std::format("%.2f s ({})", T("Timing|own"));
				const auto offText = std::string(T("Timing|off"));
				for (const auto id : iconForms) {
					const auto form = RE::TESForm::LookupByID(id);
					if (!SpellTiming::CanHaveTiming(form) || (onlyOnBarTiming && !onBar.contains(id)) || !Contains(FormLabel(form), timingSearch)) {
						continue;
					}
					const auto timing = SpellTiming::Get(form);
					if (onlyChangedTiming && timing.Empty()) {
						continue;
					}
					++shown;
					PushID(static_cast<int>(id));
					TableNextRow();
					TableNextColumn();
					IconImage(form, iconSize);
					SameLine();
					AlignTextToFramePadding();
					Text("%s", FormLabel(form).c_str());
					SameLine();
					TextColored(kGrey, "%s", TypeName(form));

					TableNextColumn();
					if (SpellTiming::CanHaveCastTime(form)) {
						// unchanged: the spell's own time (the slider starts there)
						const bool own = timing.castTime <= 0.0f;
						TimingSlider(form, timing, &SpellTiming::Timing::castTime, own ? OwnCastTime(form) : timing.castTime, SpellTiming::kMinCastTime,
							SpellTiming::kMaxCastTime, "##castTime", own ? ownText.c_str() : "%.2f s");
					} else {
						AlignTextToFramePadding();
						TextDisabled("%s", T("while held"));
					}

					TableNextColumn();
					TimingSlider(form, timing, &SpellTiming::Timing::cooldown, timing.cooldown, 0.0f, SpellTiming::kMaxCooldown, "##cooldown",
						timing.cooldown <= 0.0f ? offText.c_str() : "%.1f s");

					TableNextColumn();
					if (!timing.Empty() && SmallButton(Id("Reset", "reset").c_str())) {
						SpellTiming::Set(form, {});
					}
					PopID();
				}
				EndTable();
			}
			if (shown == 0) {
				TextDisabled("%s", T("Nothing found."));
			}
		}
		EndChild();
	}

	void __stdcall RenderProfilesPage()
	{
		RefreshProfiles(false);
		const auto player = RE::PlayerCharacter::GetSingleton();
		const bool inGame = player && player->Is3DLoaded();

		LanguageOption();

		SeparatorText(T("Profiles"));
		TextWrapped("%s", T("A profile stores all your settings (layout, colors, keys, extra bars) and, if you want, what's on this character's bar."));

		SeparatorText(T("Save"));
		SetNextItemWidth(260.0f);
		InputText(Id("Name", "profileName").c_str(), profileName, sizeof(profileName));
		BeginDisabled(!inGame);
		Checkbox(Id("Include what's on my bar", "saveBindings").c_str(), &saveBindings);
		EndDisabled();
		if (Button(Id("Save profile", "saveProfile").c_str())) {
			profileStatus = Profiles::Save(profileName, saveBindings && inGame) ? F("Saved '{}'", profileName) : T("Could not save (check the name)");
			RefreshProfiles(true);
		}

		SeparatorText(T("Load"));
		if (BeginListBox("##profiles", ImVec2{ -1.0f, 200.0f })) {
			for (int i = 0; i < static_cast<int>(profiles.size()); ++i) {
				if (Selectable(profiles[i].name.c_str(), selectedProfile == i)) {
					selectedProfile = i;
				}
			}
			EndListBox();
		}
		if (profiles.empty()) {
			TextDisabled("%s", T("No profiles yet."));
		}

		const bool valid = selectedProfile >= 0 && selectedProfile < static_cast<int>(profiles.size());
		BeginDisabled(!inGame);
		Checkbox(Id("Also load what's on the bar (if the profile has it)", "loadBindings").c_str(), &loadBindings);
		EndDisabled();
		BeginDisabled(!valid);
		if (Button(Id("Load", "loadProfile").c_str())) {
			profileStatus = Profiles::Load(profiles[selectedProfile], loadBindings && inGame) ? F("Loaded '{}'", profiles[selectedProfile].name) : T("Could not load profile");
		}
		SameLine();
		if (Button(Id("Delete", "deleteProfile").c_str())) {
			profileStatus = Profiles::Delete(profiles[selectedProfile]) ? T("Deleted") : T("Could not delete");
			selectedProfile = -1;
			RefreshProfiles(true);
		}
		EndDisabled();

		SeparatorText(T("Defaults"));
		if (Button(Id("Reset all settings to defaults", "resetAll").c_str())) {
			Config::ResetToDefaults();
			profileStatus = T("Settings reset");
		}

		if (!profileStatus.empty()) {
			Spacing();
			TextColored(kGold, "%s", profileStatus.c_str());
		}
		Spacing();
		TextDisabled("%s", F("Profiles are saved in {} (with Mod Organizer 2: in the overwrite folder).", Profiles::Dir().make_preferred().string()).c_str());
	}
	std::string WeaponBarName(const WeaponBar& a_bar)
	{
		if (a_bar.weapon) {
			const auto weapon = RE::TESForm::LookupByID(a_bar.weapon);
			return weapon ? FormLabel(weapon) : std::format("{:08X}", a_bar.weapon);
		}
		const auto kind = static_cast<int>(a_bar.kind) - static_cast<int>(WeaponKind::kOneHanded);
		return kind >= 0 && kind < static_cast<int>(std::size(kWeaponKindNames)) ? T(kWeaponKindNames[kind]) : "?";
	}

	namespace
	{
		// ---- specific hotbar ----------------------------------------------------------------

		char                    weaponSearch[128]{};
		std::string             weaponSearched{ "\x01" };
		std::vector<RE::FormID> weaponResults;  // loaded weapons whose names hold weaponSearch
		char                    pickSearch[128]{};
		int                     pickBar{ -1 };  // the slot a spell is being picked for
		int                     pickSlot{ -1 };

		const char* KindName(WeaponKind a_kind)
		{
			return T(kWeaponKindNames[static_cast<int>(a_kind) - static_cast<int>(WeaponKind::kOneHanded)]);
		}

		int FindWeaponBar(RE::FormID a_weapon, WeaponKind a_kind)
		{
			const auto& bars = Bindings::WeaponBars();
			for (int i = 0; i < static_cast<int>(bars.size()); ++i) {
				if (a_weapon ? bars[i].weapon == a_weapon : (bars[i].weapon == 0 && bars[i].kind == a_kind)) {
					return i;
				}
			}
			return -1;
		}

		// "Add" for a weapon / kind without a bar, "in the list" for one with
		void AddBarButton(const std::string& a_label, RE::FormID a_weapon, WeaponKind a_kind)
		{
			if (FindWeaponBar(a_weapon, a_kind) >= 0) {
				TextDisabled("%s", T("in the list"));
			} else if (SmallButton(a_label.c_str())) {
				Bindings::AddWeaponBar(a_weapon, a_kind);
			}
		}

		void SearchWeapons()
		{
			if (weaponSearched == weaponSearch) {
				return;
			}
			weaponSearched = weaponSearch;
			weaponResults.clear();
			const auto data = RE::TESDataHandler::GetSingleton();
			if (!data || weaponSearched.size() < 2) {
				return;
			}
			std::vector<RE::TESObjectWEAP*> found;
			for (const auto weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
				if (weapon && weapon->GetPlayable() && Bindings::KindOfWeapon(weapon) != WeaponKind::kNone && weapon->GetName()[0] &&
					Contains(weapon->GetName(), weaponSearched)) {
					found.push_back(weapon);
					if (found.size() >= 40) {
						break;
					}
				}
			}
			std::ranges::sort(found, {}, [](RE::TESObjectWEAP* a_weapon) { return std::string_view(a_weapon->GetName()); });
			std::ranges::transform(found, std::back_inserter(weaponResults), &RE::TESForm::GetFormID);
		}

		// a slot of a weapon bar: its picture as a button
		bool SlotButton(RE::TESForm* a_form, float a_size)
		{
			const auto icon = a_form ? Icons::ForForm(a_form) : Icons::Named("BAR_EMPTY");
			const auto texture = icon.texture ? icon.texture : AtlasTexture(icon.atlas);
			if (!texture) {
				return Button("##slot", ImVec2{ a_size, a_size });
			}
			const auto channel = [&](int a_shift) { return ((icon.rgb >> a_shift) & 0xFF) / 255.0f; };
			return ImageButton("##slot", texture, ImVec2{ a_size, a_size }, ImVec2{ icon.u0, icon.v0 }, ImVec2{ icon.u1, icon.v1 },
				ImVec4{ 0.0f, 0.0f, 0.0f, 0.35f }, ImVec4{ channel(16), channel(8), channel(0), 1.0f });
		}

		// the spells, powers and shouts the player knows, to put on the slot picked
		void SpellPicker()
		{
			if (!BeginPopup("##pickSpell")) {
				return;
			}
			const auto page = Bindings::WeaponBarPage(pickBar);
			if (Bindings::WeaponBarIndex(page) < 0 || pickSlot < 0) {
				CloseCurrentPopup();
				EndPopup();
				return;
			}
			TextColored(kGold, "%s", F("Pick for slot {}", pickSlot + 1).c_str());
			SetNextItemWidth(300.0f);
			InputTextWithHint("##pickSearch", T("Search"), pickSearch, sizeof(pickSearch));
			const float iconSize = GetFrameHeight();
			if (BeginChild("##pickList", ImVec2{ 420.0f, 360.0f }, ImGuiChildFlags_Border)) {
				int shown = 0;
				for (const auto id : iconForms) {
					const auto form = RE::TESForm::LookupByID(id);
					if (!form || !(form->Is(RE::FormType::Spell) || form->Is(RE::FormType::Shout)) || !Actions::IsAvailable(form) ||
						!Contains(FormLabel(form), pickSearch)) {
						continue;
					}
					++shown;
					PushID(static_cast<int>(id));
					IconImage(form, iconSize);
					SameLine();
					if (Selectable(std::format("{}  ({})", FormLabel(form), TypeName(form)).c_str())) {
						Bindings::Get(page, pickSlot) = { id, Hand::kAuto };
						CloseCurrentPopup();
					}
					PopID();
				}
				if (shown == 0) {
					TextDisabled("%s", T("Nothing found."));
				}
			}
			EndChild();
			EndPopup();
		}
	}

	void __stdcall RenderSpecificHotbarPage()
	{
		std::scoped_lock lock(Config::Lock());
		const auto&      s = Config::Get();

		TextWrapped("%s", T("Give a weapon, or a kind of weapon, a hotbar of its own. While it is in your hand, its bar takes the main bar's "
							"place: the slot keys use its spells. A weapon's own bar wins over its kind's."));
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			TextWrapped("%s", T("Load a save to see your spells."));
			return;
		}
		RefreshIconForms();

		SeparatorText(T("In your hands"));
		const auto right = player->GetEquippedObject(false);
		for (const bool left : { false, true }) {
			const auto object = player->GetEquippedObject(left);
			if (left && object && object == right) {
				continue;  // a two-handed weapon or a bow: both hands
			}
			PushID(left ? 1 : 0);
			AlignTextToFramePadding();
			Text("%s", left ? T("Left hand:") : T("Right hand:"));
			SameLine();
			const auto weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr;
			const auto kind = Bindings::KindOfWeapon(weapon);
			if (kind == WeaponKind::kNone) {
				TextDisabled("%s", T("no weapon"));
				PopID();
				continue;
			}
			Text("%s", FormLabel(weapon).c_str());
			SameLine();
			PushID("own");
			AddBarButton(T("Add this weapon"), weapon->GetFormID(), WeaponKind::kNone);
			PopID();
			SameLine();
			TextDisabled("|");
			SameLine();
			AddBarButton(F("Add {}", KindName(kind)), 0, kind);
			PopID();
		}

		SeparatorText(T("Kinds of weapons"));
		for (int k = static_cast<int>(WeaponKind::kOneHanded); k < static_cast<int>(WeaponKind::kTotal); ++k) {
			const auto kind = static_cast<WeaponKind>(k);
			PushID(k + 100);
			AlignTextToFramePadding();
			Text("%s", KindName(kind));
			SameLine(220.0f);
			AddBarButton(T("Add"), 0, kind);
			PopID();
		}

		SeparatorText(T("Find a weapon"));
		SetNextItemWidth(260.0f);
		InputTextWithHint("##weaponSearch", T("part of its name"), weaponSearch, sizeof(weaponSearch));
		SearchWeapons();
		if (weaponSearched.size() >= 2 && weaponResults.empty()) {
			TextDisabled("%s", T("No weapon has that in its name."));
		}
		for (const auto id : weaponResults) {
			const auto weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
			if (!weapon) {
				continue;
			}
			PushID(static_cast<int>(id));
			AddBarButton(T("Add"), id, WeaponKind::kNone);
			SameLine();
			Text("%s", FormLabel(weapon).c_str());
			SameLine();
			TextDisabled("%s", KindName(Bindings::KindOfWeapon(weapon)));
			PopID();
		}

		SeparatorText(T("Your weapon bars"));
		auto& bars = Bindings::WeaponBars();
		if (bars.empty()) {
			TextDisabled("%s", T("None yet. Add a weapon or a kind of weapon above."));
			return;
		}
		TextWrapped("%s", T("Click a slot to put a spell, power or shout you know on it. Right click empties the slot. Hands and the "
							"rest: on the Bindings page, in this bar's tab. Spells can also be put on it from the Magic menu while "
							"the weapon is in your hand."));
		const auto  active = Bindings::MainPage();
		const float size = GetFrameHeight() * 1.6f;
		bool        openPicker = false;
		for (int i = 0; i < static_cast<int>(bars.size()); ++i) {
			const auto page = Bindings::WeaponBarPage(i);
			PushID(i + 1000);
			const bool open = CollapsingHeader(std::format("{}###weaponBar", WeaponBarName(bars[i])).c_str(), ImGuiTreeNodeFlags_DefaultOpen);
			if (page == active) {
				SameLine();
				TextColored(kGold, "%s", T("in use now"));
			}
			if (open) {
				for (int slot = 0; slot < s.slotCount; ++slot) {
					if (slot % 10 != 0) {
						SameLine();
					}
					PushID(slot);
					const auto form = Bindings::GetForm(page, slot);
					if (SlotButton(form, size)) {
						pickBar = i;
						pickSlot = slot;
						pickSearch[0] = '\0';
						openPicker = true;
					}
					if (form && IsItemClicked(ImGuiMouseButton_Right)) {
						Bindings::Clear(page, slot);
					}
					if (IsItemHovered()) {
						SetTooltip("%s\n%s", F("Slot {}", slot + 1).c_str(), form ? FormLabel(form).c_str() : T("empty"));
					}
					PopID();
				}
				if (SmallButton(Id("Remove this bar", "removeBar").c_str())) {
					Bindings::RemoveWeaponBar(i);
					PopID();
					break;
				}
			}
			PopID();
		}
		if (openPicker) {
			OpenPopup("##pickSpell");
		}
		SpellPicker();
	}
}
