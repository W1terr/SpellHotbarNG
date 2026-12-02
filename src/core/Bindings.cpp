#include "core/Bindings.h"

#include "casting/ShoutCooldowns.h"
#include "casting/SpellTiming.h"
#include "core/ItemFamilies.h"
#include "core/Records.h"
#include "core/Util.h"

namespace Bindings
{
	namespace
	{
		constexpr std::uint32_t kSerializationID = 'SHNG';
		constexpr std::uint32_t kRecordBindings = 'BIND';
		constexpr std::uint32_t kRecordReady = 'REDY';
		constexpr std::uint32_t kRecordVersion = 1;
		constexpr std::uint32_t kBindingsVersion = 4;  // v2: + slot mode, v4: + gear set (v3 was a test build's cast time)
		constexpr std::uint32_t kRecordWeaponBars = 'WBAR';
		constexpr std::uint32_t kWeaponBarsVersion = 1;

		std::array<std::array<SlotBinding, kMaxSlots>, kPageCount> slots{};
		SlotBinding                                                readySpell{};
		SlotBinding                                                readyPotion{};
		std::vector<WeaponBar>                                     weaponBars;

		// Bound forms that were favorites at the last check (option "Unfavoriting removes it from the bar")
		std::unordered_map<RE::FormID, bool> favoriteSeen;
		float                                favoriteTimer{ 0.0f };
		constexpr float                      kFavoriteCheckInterval = 0.25f;

		// Whether the player has the form in the favorites; nullopt if that can't be told (item not in the inventory,
		// e.g. the last potion was drunk: that keeps its slot)
		std::optional<bool> IsFavorite(const RE::TESForm* a_form)
		{
			if (a_form->Is(RE::FormType::Spell, RE::FormType::Shout)) {
				const auto favorites = RE::MagicFavorites::GetSingleton();
				return favorites && std::ranges::find(favorites->spells, a_form) != favorites->spells.end();
			}
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto changes = player ? player->GetInventoryChanges() : nullptr;
			if (!changes || !changes->entryList) {
				return std::nullopt;
			}
			for (const auto entry : *changes->entryList) {
				if (entry && entry->object == a_form) {
					return entry->countDelta > 0 ? std::optional(entry->IsFavorited()) : std::nullopt;
				}
			}
			return std::nullopt;
		}

		void WriteReady(SKSE::SerializationInterface* a_intfc)
		{
			if (!a_intfc->OpenRecord(kRecordReady, kRecordVersion)) {
				logs::error("Failed to open ready slots record");
				return;
			}
			a_intfc->WriteRecordData(readySpell.form);
			a_intfc->WriteRecordData(static_cast<std::uint8_t>(readySpell.hand));
			a_intfc->WriteRecordData(readyPotion.form);
		}

		// v2 (a 1.9.5 test build) also had a cast time, which is skipped
		void ReadReady(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
		{
			RE::FormID   spell = 0, potion = 0;
			std::uint8_t hand = 0;
			a_intfc->ReadRecordData(spell);
			a_intfc->ReadRecordData(hand);
			a_intfc->ReadRecordData(potion);
			if (a_version >= 2) {
				float castTime = 0.0f;
				a_intfc->ReadRecordData(castTime);
			}

			const auto resolve = [&](RE::FormID a_form) -> RE::FormID {
				RE::FormID resolved = 0;
				return a_form && a_intfc->ResolveFormID(a_form, resolved) && RE::TESForm::LookupByID(resolved) ? resolved : 0;
			};
			readySpell = { resolve(spell), static_cast<Hand>(std::min<std::uint8_t>(hand, 3)) };
			readyPotion = { resolve(potion), Hand::kAuto };
		}

		bool Valid(Page a_page, int a_slot)
		{
			const auto page = static_cast<int>(a_page);
			if (a_slot < 0 || a_slot >= kMaxSlots) {
				return false;
			}
			if (IsWeaponBar(a_page)) {
				return page - kWeaponBarPage < static_cast<int>(weaponBars.size());
			}
			return page >= 0 && page < kPageCount;
		}

		// ---- co-save / profile pieces shared by the bars ------------------------------------------------------------

		void SetItems(SlotBinding& a_binding, const std::vector<RE::FormID>& a_items);  // below, with the gear sets

		// one slot: form, hand, mode, a gear set's other items (the BIND v4 layout after page and slot)
		void WriteBinding(SKSE::SerializationInterface* a_intfc, const SlotBinding& a_binding)
		{
			a_intfc->WriteRecordData(a_binding.form);
			a_intfc->WriteRecordData(static_cast<std::uint8_t>(a_binding.hand));
			a_intfc->WriteRecordData(static_cast<std::uint8_t>(a_binding.mode));
			const auto items = Items(a_binding);
			a_intfc->WriteRecordData(static_cast<std::uint8_t>(items.size() - 1));
			for (std::size_t i = 1; i < items.size(); ++i) {
				a_intfc->WriteRecordData(items[i]);
			}
		}

		// items of removed plugins drop out, the rest of a set stays; nullopt when nothing is left
		std::optional<SlotBinding> ReadBinding(SKSE::SerializationInterface* a_intfc)
		{
			RE::FormID   form = 0;
			std::uint8_t hand = 0, mode = 0, others = 0;
			a_intfc->ReadRecordData(form);
			a_intfc->ReadRecordData(hand);
			a_intfc->ReadRecordData(mode);
			a_intfc->ReadRecordData(others);
			std::vector<RE::FormID> items{ form };
			for (std::uint8_t k = 0; k < others; ++k) {
				RE::FormID other = 0;
				a_intfc->ReadRecordData(other);
				items.push_back(other);
			}
			std::erase_if(items, [&](RE::FormID& a_item) {
				RE::FormID resolved = 0;
				if (!a_intfc->ResolveFormID(a_item, resolved) || !RE::TESForm::LookupByID(resolved)) {
					return true;
				}
				a_item = resolved;
				return false;
			});
			if (items.empty()) {
				return std::nullopt;
			}
			SlotBinding binding{ 0, static_cast<Hand>(std::min<std::uint8_t>(hand, 3)), static_cast<SlotMode>(std::min<std::uint8_t>(mode, 2)) };
			SetItems(binding, items);
			return binding;
		}

		void WriteWeaponBars(SKSE::SerializationInterface* a_intfc)
		{
			if (!a_intfc->OpenRecord(kRecordWeaponBars, kWeaponBarsVersion)) {
				logs::error("Failed to open weapon bars record");
				return;
			}
			a_intfc->WriteRecordData(static_cast<std::uint32_t>(weaponBars.size()));
			for (const auto& bar : weaponBars) {
				a_intfc->WriteRecordData(bar.weapon);
				a_intfc->WriteRecordData(static_cast<std::uint8_t>(bar.kind));
				const auto filled = static_cast<std::uint8_t>(std::ranges::count_if(bar.slots, [](const SlotBinding& a_slot) { return !a_slot.Empty(); }));
				a_intfc->WriteRecordData(filled);
				for (int slot = 0; slot < kMaxSlots; ++slot) {
					if (!bar.slots[slot].Empty()) {
						a_intfc->WriteRecordData(static_cast<std::uint8_t>(slot));
						WriteBinding(a_intfc, bar.slots[slot]);
					}
				}
			}
		}

		void ReadWeaponBars(SKSE::SerializationInterface* a_intfc)
		{
			std::uint32_t count = 0;
			a_intfc->ReadRecordData(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				WeaponBar    bar;
				std::uint8_t kind = 0, filled = 0;
				a_intfc->ReadRecordData(bar.weapon);
				a_intfc->ReadRecordData(kind);
				a_intfc->ReadRecordData(filled);
				bar.kind = static_cast<WeaponKind>(std::min<std::uint8_t>(kind, static_cast<std::uint8_t>(WeaponKind::kTotal) - 1));
				for (std::uint8_t k = 0; k < filled; ++k) {
					std::uint8_t slot = 0;
					a_intfc->ReadRecordData(slot);
					const auto binding = ReadBinding(a_intfc);
					if (binding && slot < kMaxSlots) {
						bar.slots[slot] = *binding;
					}
				}
				// a bar for a weapon of a removed plugin goes
				if (bar.weapon) {
					RE::FormID resolved = 0;
					if (!a_intfc->ResolveFormID(bar.weapon, resolved) || !RE::TESForm::LookupByID<RE::TESObjectWEAP>(resolved)) {
						continue;
					}
					bar.weapon = resolved;
				} else if (bar.kind == WeaponKind::kNone) {
					continue;
				}
				weaponBars.push_back(bar);
			}
			logs::info("Loaded {} weapon bar(s)", weaponBars.size());
		}

		json BindingToJson(const SlotBinding& a_binding)
		{
			json entry{ { "form", Util::ToPluginKey(a_binding.form) }, { "hand", static_cast<int>(a_binding.hand) },
				{ "mode", static_cast<int>(a_binding.mode) } };
			if (a_binding.IsGearSet()) {
				json set = json::array();
				for (const auto id : a_binding.set) {
					if (auto other = id ? Util::ToPluginKey(id) : std::string{}; !other.empty()) {
						set.push_back(std::move(other));
					}
				}
				entry["set"] = std::move(set);
			}
			return entry;
		}

		std::optional<SlotBinding> BindingFromJson(const json& a_entry)
		{
			const auto form = Util::FromPluginKey(a_entry.value("form", ""s));
			if (!form || !RE::TESForm::LookupByID(form)) {
				return std::nullopt;
			}
			SlotBinding binding{ form, static_cast<Hand>(std::clamp(a_entry.value("hand", 0), 0, 3)),
				static_cast<SlotMode>(std::clamp(a_entry.value("mode", 0), 0, 2)) };
			if (const auto set = a_entry.find("set"); set != a_entry.end() && set->is_array()) {
				std::vector<RE::FormID> items{ form };
				for (const auto& other : *set) {
					const auto id = other.is_string() ? Util::FromPluginKey(other.get<std::string>()) : 0;
					if (id && RE::TESForm::LookupByID(id)) {
						items.push_back(id);
					}
				}
				SetItems(binding, items);
			}
			return binding;
		}

		// ---- gear sets ---------------------------------------------------------------------------------------------

		enum class GearKind
		{
			kNone,
			kWeapon,  // one-handed: two-handed weapons, bows and crossbows can't be in a set
			kArmor
		};

		GearKind KindOf(const RE::TESForm* a_form)
		{
			if (const auto weapon = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr) {
				using Type = RE::WEAPON_TYPE;
				switch (weapon->GetWeaponType()) {
				case Type::kTwoHandSword:
				case Type::kTwoHandAxe:
				case Type::kBow:
				case Type::kCrossbow:
					return GearKind::kNone;
				default:
					return GearKind::kWeapon;
				}
			}
			return a_form && a_form->Is(RE::FormType::Armor) ? GearKind::kArmor : GearKind::kNone;
		}

		int OwnedCount(const RE::TESForm* a_form)
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto changes = player ? player->GetInventoryChanges() : nullptr;
			const auto object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
			return changes && object ? changes->GetItemCount(const_cast<RE::TESBoundObject*>(object)) : 0;
		}

		// the slot holds a_items (first one = `form`), hand and mode kept; no items empties it
		void SetItems(SlotBinding& a_binding, const std::vector<RE::FormID>& a_items)
		{
			if (a_items.empty()) {
				a_binding = {};
				return;
			}
			a_binding.form = a_items[0];
			a_binding.set = {};
			for (std::size_t i = 1; i < a_items.size() && i < kMaxGearSet; ++i) {
				a_binding.set[i - 1] = a_items[i];
			}
		}

		// every copy of the item (unfavorited), or only the last (a weapon set with it in both hands)
		bool RemoveItem(SlotBinding& a_binding, RE::FormID a_form, bool a_allCopies = true)
		{
			auto items = Items(a_binding);
			if (a_allCopies) {
				if (std::erase(items, a_form) == 0) {
					return false;
				}
			} else if (const auto last = std::ranges::find(items.rbegin(), items.rend(), a_form); last != items.rend()) {
				items.erase(std::next(last).base());
			} else {
				return false;
			}
			if (a_binding.IsGearSet()) {
				a_binding.hand = Hand::kAuto;  // a weapon set's hands were for the two of them
			}
			SetItems(a_binding, items);
			return true;
		}

		// nullopt: not a gear set bind, the slot is bound as without the option
		std::optional<MenuBind> BindToSet(SlotBinding& a_binding, const RE::TESForm* a_form)
		{
			const auto kind = KindOf(a_form);
			if (kind == GearKind::kNone || KindOf(RE::TESForm::LookupByID(a_binding.form)) != kind) {
				return std::nullopt;
			}
			const auto id = a_form->GetFormID();
			auto       items = Items(a_binding);
			if (std::ranges::find(items, id) != items.end()) {
				if (!a_binding.IsGearSet()) {
					// one weapon: its hand cycles right -> left -> both hands (a set with it twice, if 2 are owned) -> right
					if (kind == GearKind::kWeapon && a_binding.hand == Hand::kLeft && OwnedCount(a_form) >= 2) {
						SetItems(a_binding, { id, id });
						a_binding.hand = Hand::kAuto;
						return MenuBind::kAddedToSet;
					}
					return std::nullopt;  // its hand cycles / it's cleared as before
				}
				RemoveItem(a_binding, id, false);  // a weapon twice: back to one, in the right hand
				return MenuBind::kRemovedFromSet;
			}
			if (items.size() >= static_cast<std::size_t>(kind == GearKind::kWeapon ? kMaxWeaponSet : kMaxGearSet)) {
				return MenuBind::kSetRefused;
			}
			if (kind == GearKind::kArmor) {
				const auto mask = a_form->As<RE::TESObjectARMO>()->GetSlotMask().underlying();
				for (const auto other : items) {
					const auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(other);
					if (armor && (armor->GetSlotMask().underlying() & mask) != 0) {
						return MenuBind::kSetRefused;  // they can't be worn together
					}
				}
			}
			items.push_back(id);
			SetItems(a_binding, items);
			a_binding.hand = Hand::kAuto;  // weapons: the first one in the right hand, the second in the left
			return MenuBind::kAddedToSet;
		}

		void OnSave(SKSE::SerializationInterface* a_intfc)
		{
			std::scoped_lock lock(Config::Lock());

			std::vector<std::tuple<std::uint8_t, std::uint8_t, SlotBinding>> entries;
			for (int page = 0; page < kPageCount; ++page) {
				for (int slot = 0; slot < kMaxSlots; ++slot) {
					const auto& binding = slots[page][slot];
					if (!binding.Empty()) {
						entries.emplace_back(static_cast<std::uint8_t>(page), static_cast<std::uint8_t>(slot), binding);
					}
				}
			}

			if (!a_intfc->OpenRecord(kRecordBindings, kBindingsVersion)) {
				logs::error("Failed to open bindings record");
				return;
			}
			const auto count = static_cast<std::uint32_t>(entries.size());
			a_intfc->WriteRecordData(count);
			for (const auto& [page, slot, binding] : entries) {
				a_intfc->WriteRecordData(page);
				a_intfc->WriteRecordData(slot);
				WriteBinding(a_intfc, binding);
			}
			logs::info("Saved {} slot bindings", count);
			WriteReady(a_intfc);
			WriteWeaponBars(a_intfc);
			ShoutCooldowns::Save(a_intfc);
			SpellTiming::Save(a_intfc);
		}

		void OnLoad(SKSE::SerializationInterface* a_intfc)
		{
			std::scoped_lock lock(Config::Lock());
			ClearAll();
			weaponBars.clear();

			std::uint32_t type, version, length;
			while (a_intfc->GetNextRecordInfo(type, version, length)) {
				if (type == kRecordReady && version >= 1 && version <= 2) {
					ReadReady(a_intfc, version);
					continue;
				}
				if (type == kRecordWeaponBars && version == kWeaponBarsVersion) {
					ReadWeaponBars(a_intfc);
					continue;
				}
				if (type == ShoutCooldowns::kRecord) {
					ShoutCooldowns::Load(a_intfc, version);
					continue;
				}
				if (type == SpellTiming::kRecord) {
					SpellTiming::LoadRecord(a_intfc, version);
					continue;
				}
				// v3 (a 1.9.5 test build) also had a cast time per slot, which is skipped
				if (type != kRecordBindings || version < 1 || version > kBindingsVersion) {
					logs::warn("Unknown co-save record {:X} v{}", type, version);
					continue;
				}
				std::uint32_t count = 0;
				a_intfc->ReadRecordData(count);
				std::uint32_t restored = 0;
				for (std::uint32_t i = 0; i < count; ++i) {
					std::uint8_t page = 0, slot = 0, hand = 0, mode = 0;
					RE::FormID   form = 0;
					a_intfc->ReadRecordData(page);
					a_intfc->ReadRecordData(slot);
					a_intfc->ReadRecordData(form);
					a_intfc->ReadRecordData(hand);
					if (version >= 2) {
						a_intfc->ReadRecordData(mode);
					}
					if (version == 3) {
						float castTime = 0.0f;
						a_intfc->ReadRecordData(castTime);
					}
					std::vector<RE::FormID> items{ form };
					if (version >= 4) {
						std::uint8_t others = 0;
						a_intfc->ReadRecordData(others);
						for (std::uint8_t k = 0; k < others; ++k) {
							RE::FormID other = 0;
							a_intfc->ReadRecordData(other);
							items.push_back(other);
						}
					}

					// items of removed plugins drop out, the rest of a set stays
					std::erase_if(items, [&](RE::FormID& a_item) {
						RE::FormID resolved = 0;
						if (!a_intfc->ResolveFormID(a_item, resolved) || !RE::TESForm::LookupByID(resolved)) {
							return true;
						}
						a_item = resolved;
						return false;
					});
					if (items.empty() || !Valid(static_cast<Page>(page), slot)) {
						continue;
					}
					auto& binding = slots[page][slot];
					binding = { 0, static_cast<Hand>(std::min<std::uint8_t>(hand, 3)), static_cast<SlotMode>(std::min<std::uint8_t>(mode, 2)) };
					SetItems(binding, items);
					++restored;
				}
				logs::info("Loaded {} of {} slot bindings", restored, count);
			}
		}

		void OnRevert(SKSE::SerializationInterface*)
		{
			std::scoped_lock lock(Config::Lock());
			ClearAll();
			weaponBars.clear();
			ShoutCooldowns::Clear();
			SpellTiming::Clear();
		}
	}

	SlotBinding& Get(Page a_page, int a_slot)
	{
		static SlotBinding empty{};
		if (a_slot == kReadySpellSlot) {
			return readySpell;
		}
		if (a_slot == kReadyPotionSlot) {
			return readyPotion;
		}
		if (!Valid(a_page, a_slot)) {
			empty = {};
			return empty;
		}
		if (IsWeaponBar(a_page)) {
			return weaponBars[static_cast<int>(a_page) - kWeaponBarPage].slots[a_slot];
		}
		return slots[static_cast<int>(a_page)][a_slot];
	}

	RE::TESForm* GetForm(Page a_page, int a_slot)
	{
		const auto& binding = Get(a_page, a_slot);
		return binding.Empty() ? nullptr : ItemFamilies::Resolve(RE::TESForm::LookupByID(binding.form));
	}

	void Set(Page a_page, int a_slot, RE::FormID a_form, Hand a_hand)
	{
		if (Valid(a_page, a_slot) || IsReadySlot(a_slot)) {
			Get(a_page, a_slot) = { a_form, a_hand };
		}
	}

	void Clear(Page a_page, int a_slot)
	{
		Set(a_page, a_slot, 0, Hand::kAuto);
	}

	void ClearAll()
	{
		for (auto& page : slots) {
			page.fill({});
		}
		readySpell = {};
		readyPotion = {};
		favoriteSeen.clear();
	}

	void UpdateFavorites(float a_delta)
	{
		if (!Config::Get().unfavoriteRemoves) {
			favoriteSeen.clear();
			return;
		}
		favoriteTimer += a_delta;
		if (favoriteTimer < kFavoriteCheckInterval) {
			return;
		}
		favoriteTimer = 0.0f;

		std::vector<SlotBinding*> bound;
		for (auto& page : slots) {
			for (auto& binding : page) {
				bound.push_back(&binding);
			}
		}
		for (auto& bar : weaponBars) {
			for (auto& binding : bar.slots) {
				bound.push_back(&binding);
			}
		}
		bound.push_back(&readySpell);
		bound.push_back(&readyPotion);

		std::vector<RE::FormID> ids;
		for (const auto binding : bound) {
			std::ranges::copy(Items(*binding), std::back_inserter(ids));
		}

		std::unordered_map<RE::FormID, bool> seen;
		for (const auto id : ids) {
			if (seen.contains(id)) {
				continue;
			}
			const auto form = RE::TESForm::LookupByID(id);
			const auto now = form ? IsFavorite(form) : std::nullopt;
			const auto before = favoriteSeen.find(id);
			const bool wasFavorite = before != favoriteSeen.end() && before->second;
			if (!now) {
				seen[id] = wasFavorite;  // can't tell right now: remember what it was
				continue;
			}
			seen[id] = *now;
			if (wasFavorite && !*now) {
				// unfavorited, like a vanilla favorite hotkey: off the bar (every slot holding it, also in gear sets)
				int cleared = 0;
				for (const auto other : bound) {
					cleared += RemoveItem(*other, id) ? 1 : 0;
				}
				logs::info("{} was unfavorited: removed from {} slot(s)", form->GetName(), cleared);
			}
		}
		favoriteSeen = std::move(seen);
	}

	MenuBind BindFromMenu(Page a_page, int a_slot, RE::TESForm* a_form)
	{
		if (!a_form || !(Valid(a_page, a_slot) || IsReadySlot(a_slot))) {
			return MenuBind::kCleared;
		}
		auto& binding = Get(a_page, a_slot);
		if (Config::Get().gearSets && !IsReadySlot(a_slot) && !binding.Empty()) {
			if (const auto result = BindToSet(binding, a_form)) {
				return *result;
			}
		}
		if (binding.form != a_form->GetFormID() || binding.IsGearSet()) {
			binding = { a_form->GetFormID(), Hand::kAuto };
			return MenuBind::kBound;
		}
		if (!UsesHand(a_form)) {
			binding = {};
			return MenuBind::kCleared;
		}
		switch (binding.hand) {
		case Hand::kLeft:
			binding.hand = a_form->Is(RE::FormType::Weapon) ? Hand::kAuto : Hand::kBoth;
			break;
		case Hand::kBoth:
			binding.hand = Hand::kAuto;
			break;
		default:
			binding.hand = Hand::kLeft;
			break;
		}
		return MenuBind::kHandChanged;
	}

	std::vector<RE::FormID> Items(const SlotBinding& a_binding)
	{
		std::vector<RE::FormID> out;
		if (a_binding.Empty()) {
			return out;
		}
		out.push_back(a_binding.form);
		for (const auto id : a_binding.set) {
			if (id != 0) {
				out.push_back(id);
			}
		}
		return out;
	}

	std::vector<RE::TESForm*> ItemForms(const SlotBinding& a_binding)
	{
		std::vector<RE::TESForm*> out;
		for (const auto id : Items(a_binding)) {
			if (const auto form = RE::TESForm::LookupByID(id)) {
				out.push_back(form);
			}
		}
		return out;
	}

	bool UsesHand(const RE::TESForm* a_form)
	{
		if (const auto spell = a_form ? a_form->As<RE::SpellItem>() : nullptr) {
			return spell->GetSpellType() == RE::MagicSystem::SpellType::kSpell && !spell->IsTwoHanded();
		}
		return a_form && (a_form->Is(RE::FormType::Scroll) || a_form->Is(RE::FormType::Weapon));
	}

	bool UsesMode(const RE::TESForm* a_form)
	{
		return a_form && (a_form->Is(RE::FormType::Spell) || a_form->Is(RE::FormType::Scroll) || a_form->Is(RE::FormType::Shout));
	}

	KeyMode ModeOf(const SlotBinding& a_binding)
	{
		switch (a_binding.mode) {
		case SlotMode::kCast:
			return KeyMode::kCast;
		case SlotMode::kEquip:
			return KeyMode::kEquip;
		default:
			return Config::Get().keyMode;
		}
	}

	bool FitsReadySlot(int a_slot, const RE::TESForm* a_form)
	{
		if (!a_form) {
			return false;
		}
		if (a_slot == kReadySpellSlot) {
			const auto spell = a_form->As<RE::SpellItem>();
			return (spell && spell->GetSpellType() == RE::MagicSystem::SpellType::kSpell) || a_form->Is(RE::FormType::Scroll);
		}
		return a_slot == kReadyPotionSlot && a_form->Is(RE::FormType::AlchemyItem);
	}

	bool IsBindable(const RE::TESForm* a_form)
	{
		if (!a_form) {
			return false;
		}
		switch (a_form->GetFormType()) {
		case RE::FormType::Spell:
			{
				const auto type = a_form->As<RE::SpellItem>()->GetSpellType();
				return type == RE::MagicSystem::SpellType::kSpell || type == RE::MagicSystem::SpellType::kPower ||
				       type == RE::MagicSystem::SpellType::kLesserPower || type == RE::MagicSystem::SpellType::kVoicePower;
			}
		case RE::FormType::Scroll:
		case RE::FormType::Shout:
		case RE::FormType::AlchemyItem:
		case RE::FormType::Weapon:
		case RE::FormType::Armor:
		case RE::FormType::Ammo:
		case RE::FormType::Light:
			return true;
		case RE::FormType::Misc:
			return Records::HasScript(a_form);  // without one, using it does nothing
		default:
			return false;
		}
	}

	json ToJson()
	{
		json out = json::array();
		for (int page = 0; page < kPageCount; ++page) {
			for (int slot = 0; slot < kMaxSlots; ++slot) {
				const auto& binding = slots[page][slot];
				if (binding.Empty()) {
					continue;
				}
				if (Util::ToPluginKey(binding.form).empty()) {
					continue;  // player made potions etc. only exist in that save
				}
				auto entry = BindingToJson(binding);
				entry["page"] = page;
				entry["slot"] = slot;
				out.push_back(std::move(entry));
			}
		}
		return out;
	}

	void FromJson(const json& a_json)
	{
		if (!a_json.is_array()) {
			return;
		}
		ClearAll();
		for (const auto& entry : a_json) {
			const auto page = entry.value("page", -1);
			const auto slot = entry.value("slot", -1);
			if (page < 0 || page >= kPageCount || !Valid(static_cast<Page>(page), slot)) {
				continue;
			}
			if (const auto binding = BindingFromJson(entry)) {
				slots[page][slot] = *binding;
			}
		}
	}

	json WeaponBarsToJson()
	{
		json out = json::array();
		for (const auto& bar : weaponBars) {
			json entry{ { "kind", static_cast<int>(bar.kind) } };
			if (bar.weapon) {
				auto key = Util::ToPluginKey(bar.weapon);
				if (key.empty()) {
					continue;  // a weapon made in that save
				}
				entry["weapon"] = std::move(key);
			}
			json filled = json::array();
			for (int slot = 0; slot < kMaxSlots; ++slot) {
				const auto& binding = bar.slots[slot];
				if (!binding.Empty() && !Util::ToPluginKey(binding.form).empty()) {
					auto item = BindingToJson(binding);
					item["slot"] = slot;
					filled.push_back(std::move(item));
				}
			}
			entry["slots"] = std::move(filled);
			out.push_back(std::move(entry));
		}
		return out;
	}

	void WeaponBarsFromJson(const json& a_json)
	{
		if (!a_json.is_array()) {
			return;
		}
		weaponBars.clear();
		for (const auto& entry : a_json) {
			WeaponBar bar;
			bar.kind = static_cast<WeaponKind>(std::clamp(entry.value("kind", 0), 0, static_cast<int>(WeaponKind::kTotal) - 1));
			if (entry.contains("weapon")) {
				bar.weapon = Util::FromPluginKey(entry.value("weapon", ""s));
				if (!bar.weapon || !RE::TESForm::LookupByID<RE::TESObjectWEAP>(bar.weapon)) {
					continue;
				}
			} else if (bar.kind == WeaponKind::kNone) {
				continue;
			}
			if (const auto filled = entry.find("slots"); filled != entry.end() && filled->is_array()) {
				for (const auto& item : *filled) {
					const auto slot = item.value("slot", -1);
					if (const auto binding = slot >= 0 && slot < kMaxSlots ? BindingFromJson(item) : std::nullopt) {
						bar.slots[slot] = *binding;
					}
				}
			}
			weaponBars.push_back(bar);
		}
	}

	std::vector<WeaponBar>& WeaponBars()
	{
		return weaponBars;
	}

	Page WeaponBarPage(int a_index)
	{
		return static_cast<Page>(kWeaponBarPage + a_index);
	}

	int WeaponBarIndex(Page a_page)
	{
		const auto index = static_cast<int>(a_page) - kWeaponBarPage;
		return index >= 0 && index < static_cast<int>(weaponBars.size()) ? index : -1;
	}

	WeaponKind KindOfWeapon(const RE::TESObjectWEAP* a_weapon)
	{
		if (!a_weapon) {
			return WeaponKind::kNone;
		}
		using Type = RE::WEAPON_TYPE;
		switch (a_weapon->GetWeaponType()) {
		case Type::kOneHandSword:
		case Type::kOneHandDagger:
		case Type::kOneHandAxe:
		case Type::kOneHandMace:
			return WeaponKind::kOneHanded;
		case Type::kTwoHandSword:
		case Type::kTwoHandAxe:
			return WeaponKind::kTwoHanded;
		case Type::kBow:
			return WeaponKind::kBow;
		case Type::kCrossbow:
			return WeaponKind::kCrossbow;
		case Type::kStaff:
			return WeaponKind::kStaff;
		default:
			return WeaponKind::kNone;  // fists
		}
	}

	int AddWeaponBar(RE::FormID a_weapon, WeaponKind a_kind)
	{
		for (int i = 0; i < static_cast<int>(weaponBars.size()); ++i) {
			const auto& bar = weaponBars[i];
			if (a_weapon ? bar.weapon == a_weapon : (bar.weapon == 0 && bar.kind == a_kind)) {
				return i;
			}
		}
		WeaponBar bar;
		bar.weapon = a_weapon;
		bar.kind = a_weapon ? WeaponKind::kNone : a_kind;
		weaponBars.push_back(bar);
		return static_cast<int>(weaponBars.size()) - 1;
	}

	void RemoveWeaponBar(int a_index)
	{
		if (a_index >= 0 && a_index < static_cast<int>(weaponBars.size())) {
			weaponBars.erase(weaponBars.begin() + a_index);
		}
	}

	Page MainPage()
	{
		const auto player = Util::Player();
		if (weaponBars.empty() || !player) {
			return Page::kMain;
		}
		const std::array hands{ player->GetEquippedObject(false), player->GetEquippedObject(true) };
		// a weapon's own bar, in either hand, wins over a kind's
		for (const auto object : hands) {
			for (int i = 0; object && i < static_cast<int>(weaponBars.size()); ++i) {
				if (weaponBars[i].weapon == object->GetFormID()) {
					return WeaponBarPage(i);
				}
			}
		}
		for (const auto object : hands) {
			const auto kind = KindOfWeapon(object ? object->As<RE::TESObjectWEAP>() : nullptr);
			for (int i = 0; kind != WeaponKind::kNone && i < static_cast<int>(weaponBars.size()); ++i) {
				if (weaponBars[i].weapon == 0 && weaponBars[i].kind == kind) {
					return WeaponBarPage(i);
				}
			}
		}
		return Page::kMain;
	}

	std::vector<Page> AllPages()
	{
		std::vector<Page> out;
		for (int page = 0; page < kPageCount; ++page) {
			out.push_back(static_cast<Page>(page));
		}
		for (int i = 0; i < static_cast<int>(weaponBars.size()); ++i) {
			out.push_back(WeaponBarPage(i));
		}
		return out;
	}

	void RegisterSerialization()
	{
		auto serialization = SKSE::GetSerializationInterface();
		serialization->SetUniqueID(kSerializationID);
		serialization->SetSaveCallback(OnSave);
		serialization->SetLoadCallback(OnLoad);
		serialization->SetRevertCallback(OnRevert);
	}
}
