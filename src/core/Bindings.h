#pragma once

#include "core/Config.h"

enum class Hand : std::uint8_t
{
	kAuto = 0,  // right hand, without the HUD letter
	kRight,
	kLeft,
	kBoth
};

// What the slot key does with this slot's spell, scroll, power or shout
enum class SlotMode : std::uint8_t
{
	kDefault = 0,  // the "What slot keys do" setting
	kCast,
	kEquip
};

// Option "Gear sets in slots": a slot can hold up to 2 one-handed weapons (right hand, left hand) or up to 4 armor
// pieces, equipped together
inline constexpr int kMaxGearSet = 4;
inline constexpr int kMaxWeaponSet = 2;

struct SlotBinding
{
	RE::FormID form{ 0 };
	Hand       hand{ Hand::kAuto };
	SlotMode   mode{ SlotMode::kDefault };
	std::array<RE::FormID, kMaxGearSet - 1> set{};  // a gear set's other items after `form`, packed from the front

	[[nodiscard]] bool Empty() const { return form == 0; }
	[[nodiscard]] bool IsGearSet() const { return form != 0 && set[0] != 0; }
};

// Oblivion style: the spell / scroll picked for the cast key and the potion picked for the potion key. These pseudo
// slots work with every function taking a slot (the page is ignored).
inline constexpr int kReadySpellSlot = -2;
inline constexpr int kReadyPotionSlot = -3;

inline bool IsReadySlot(int a_slot) { return a_slot == kReadySpellSlot || a_slot == kReadyPotionSlot; }

// Kinds of weapons a weapon bar can be for (kNone: the bar is for one weapon)
enum class WeaponKind : std::uint8_t
{
	kNone = 0,
	kOneHanded,
	kTwoHanded,
	kBow,
	kCrossbow,
	kStaff,

	kTotal
};

// A bar of its own for a weapon or a kind of weapons: while it's equipped, the bar takes the main bar's place
struct WeaponBar
{
	RE::FormID                         weapon{ 0 };  // one weapon (any copy of it), or 0 for `kind`
	WeaponKind                         kind{ WeaponKind::kNone };
	std::array<SlotBinding, kMaxSlots> slots{};
};

// Slot bindings belong to the character, so they are stored in the SKSE co-save.
// Profiles can optionally carry them as plugin-relative form ids.
namespace Bindings
{
	SlotBinding& Get(Page a_page, int a_slot);
	void         Set(Page a_page, int a_slot, RE::FormID a_form, Hand a_hand = Hand::kAuto);
	void         Clear(Page a_page, int a_slot);
	void         ClearAll();  // every slot of the main and extra bars and the ready slots (not the weapon bars)

	// The slot's item. A used up drink of a family (SunHelm's "Waterskin 3/3", "2/3", ...) gives the one of the family
	// the slot uses now.
	RE::TESForm* GetForm(Page a_page, int a_slot);

	// Option "Unfavoriting removes it from the bar": a bound spell, item, power or shout that stops being a favorite
	// leaves the bar, like a vanilla favorites hotkey. Call every frame.
	void UpdateFavorites(float a_delta);

	enum class MenuBind
	{
		kBound,
		kHandChanged,
		kCleared,
		kAddedToSet,
		kRemovedFromSet,
		kSetRefused  // gear set full, or an armor piece covering the same body part as one in the set
	};

	// Bind from a menu (like SpellHotbar2): the same form again cycles its hand right -> left -> both -> right, or
	// clears the slot for forms without a hand. With "Gear sets in slots" a weapon / armor on a slot holding that
	// kind is added to its set, and the same item again leaves the set. A one-handed weapon's cycle then gets a third
	// step when 2 copies are owned: a set with it twice, one in each hand.
	MenuBind BindFromMenu(Page a_page, int a_slot, RE::TESForm* a_form);

	// Every item of the slot: `form` and then a gear set's others (form ids, nothing for an empty slot)
	std::vector<RE::FormID> Items(const SlotBinding& a_binding);

	// The forms of Items() that exist
	std::vector<RE::TESForm*> ItemForms(const SlotBinding& a_binding);

	// Forms that can sit in a slot
	bool IsBindable(const RE::TESForm* a_form);

	// The hand only matters for one-handed spells, scrolls and weapons (weapons: right / left)
	bool UsesHand(const RE::TESForm* a_form);

	// The slot mode only matters for spells, scrolls, powers and shouts
	bool UsesMode(const RE::TESForm* a_form);

	// What the key of this binding does: its own mode, else the setting
	KeyMode ModeOf(const SlotBinding& a_binding);

	// Oblivion style: spells / scrolls for the cast key, potions for the potion key
	bool FitsReadySlot(int a_slot, const RE::TESForm* a_form);

	// ---- weapon bars (Specific Hotbar page). Their slots are Get(WeaponBarPage(i), slot) like every other page.

	std::vector<WeaponBar>& WeaponBars();
	Page                    WeaponBarPage(int a_index);
	int                     WeaponBarIndex(Page a_page);  // -1 for other pages
	WeaponKind              KindOfWeapon(const RE::TESObjectWEAP* a_weapon);

	// Adds a bar for a weapon (a_weapon) or a kind (a_weapon 0); an existing one's index if there is one
	int  AddWeaponBar(RE::FormID a_weapon, WeaponKind a_kind);
	void RemoveWeaponBar(int a_index);

	// The page the main bar shows: the weapon bar of a weapon in the player's hands (right hand first; a weapon's own
	// bar before its kind's), else Page::kMain
	Page MainPage();

	// The main bar, the extra bars and every weapon bar
	std::vector<Page> AllPages();

	json ToJson();
	void FromJson(const json& a_json);
	json WeaponBarsToJson();
	void WeaponBarsFromJson(const json& a_json);

	void RegisterSerialization();
}
