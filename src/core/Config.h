#pragma once

inline constexpr int kMaxSlots = 20;
inline constexpr int kModifierCount = 3;
inline constexpr float kMaxSlotOffset = 1000.0f;  // how far a single slot can be moved (pixels at 1080p)

// Every slot exists once per page. Holding a modifier shows / uses that modifier's page.
enum class Page : int
{
	kMain = 0,
	kModifier1,
	kModifier2,
	kModifier3,

	kTotal
};
inline constexpr int kPageCount = static_cast<int>(Page::kTotal);

// Weapon bars (Specific Hotbar page) are pages too: Page(kWeaponBarPage + index). One takes the main bar's place
// while its weapon (or kind of weapon) is equipped.
inline constexpr int kWeaponBarPage = 16;

inline bool IsExtraBar(Page a_page)
{
	const auto page = static_cast<int>(a_page);
	return page >= static_cast<int>(Page::kModifier1) && page < kPageCount;
}

inline bool IsWeaponBar(Page a_page) { return static_cast<int>(a_page) >= kWeaponBarPage; }

enum class Anchor : int
{
	kTopLeft = 0,
	kTop,
	kTopRight,
	kLeft,
	kCenter,
	kRight,
	kBottomLeft,
	kBottom,
	kBottomRight
};

enum class Visibility : int
{
	kAlways = 0,
	kCombat,
	kWeaponDrawn,
	kCombatOrWeaponDrawn,
	kNever,
	kSneaking,
	kKeyPress  // for a moment after a slot key (or the Oblivion style cast / potion key)
};

// What pressing a slot key does with spells, scrolls, powers and shouts (items always work the same)
enum class KeyMode : int
{
	kCast = 0,  // cast right away with the casting animation, nothing gets equipped
	kEquip,     // equip to the slot's hand (powers / shouts: to the voice slot), cast with the game's own controls
	kOblivion   // pick the spell (or potion) for the cast key / potion key; powers and shouts are equipped
};

// Which pictures the bar shows
enum class IconStyle : int
{
	kOwn = 0,         // the hotbar's icon lists (spell packs), item models
	kInventoryItems,  // SkyUI's inventory icons for weapons, armor, potions, ammo and torches
	kInventoryAll     // SkyUI's inventory / magic menu icons for everything
};

// Outline of a slot: the Nordic UI frame textures, or a drawn shape the icon is cut to
enum class SlotShape : int
{
	kSquare = 0,  // Nordic UI frame
	kRoundedSquare,
	kCircle,
	kHexagon,
	kDiamond
};

// How a slot shows its remaining cooldown
enum class CooldownStyle : int
{
	kRising = 0,  // a dark part that shrinks towards the bottom
	kClock        // a dark part that sweeps around like a clock hand
};

// Where always shown extra bars sit, as smaller bars next to the bar in front or at a place of their own
enum class ExtraBarPlace : int
{
	kAbove = 0,
	kBelow,
	kOwnPosition  // extraBarAnchor / extraBarOffsetX / Y, stacked downwards from there
};

// How the main bar key opens the main bar
enum class MainBarKeyMode : int
{
	kPress = 0,  // one press opens it, the next closes it
	kCombo,      // the same, but only while the modifier key is held (Shift + H)
	kHold        // open while the key is held
};

using RGBA = std::array<float, 4>;  // 0..1, the bar opacity multiplies the alpha

struct BarColors
{
	RGBA frame{ 1.0f, 1.0f, 1.0f, 1.0f };           // tint of the slot border texture
	RGBA slotBackground{ 0.0f, 0.0f, 0.0f, 1.0f };  // fill of the slot background (the texture is a white mask, half transparent)
	RGBA keyLabel{ 1.0f, 1.0f, 1.0f, 1.0f };
	RGBA text{ 1.0f, 1.0f, 1.0f, 1.0f };  // item counts, cooldown seconds, page name
	RGBA handMarker{ 1.0f, 220 / 255.0f, 120 / 255.0f, 1.0f };
	RGBA equipped{ 1.0f, 1.0f, 1.0f, 0.9f };
	RGBA cooldown{ 0.0f, 0.0f, 0.0f, 0.65f };
	RGBA chargeBar{ 90 / 255.0f, 160 / 255.0f, 1.0f, 1.0f };
	RGBA channeling{ 160 / 255.0f, 200 / 255.0f, 1.0f, 1.0f };
	RGBA noMagicka{ 1.0f, 110 / 255.0f, 110 / 255.0f, 1.0f };  // icon tint when the spell costs more than you have
	RGBA picked{ 1.0f, 210 / 255.0f, 100 / 255.0f, 1.0f };     // slot picked with slot picking (held key + D-pad)
	RGBA ready{ 1.0f, 235 / 255.0f, 170 / 255.0f, 1.0f };      // short glow when a slot's cooldown ends
};

struct Settings
{
	// layout
	int        slotCount{ 10 };
	int        columns{ 10 };
	float      iconSize{ 52.0f };  // pixels at 1080p, scaled with the screen height
	float      spacing{ 6.0f };
	SlotShape     slotShape{ SlotShape::kSquare };
	CooldownStyle cooldownStyle{ CooldownStyle::kRising };
	// each main bar slot can be moved away from its place in the grid (pixels at 1080p, x / y)
	std::array<std::array<float, 2>, kMaxSlots> slotOffsets{};
	// extra bars that stay on screen as smaller bars above / below the main bar; holding / pressing their key brings
	// them to the front and the main bar takes their small place
	std::array<bool, kModifierCount> extraBarAlwaysShown{ false, false, false };
	float                            extraBarScale{ 0.7f };
	ExtraBarPlace                    extraBarPlace{ ExtraBarPlace::kAbove };
	Anchor                           extraBarAnchor{ Anchor::kBottom };
	float                            extraBarOffsetX{ 0.0f };
	float                            extraBarOffsetY{ -200.0f };
	Anchor     anchor{ Anchor::kBottom };
	float      offsetX{ 0.0f };
	float      offsetY{ -100.0f };
	float      opacity{ 1.0f };
	Visibility visibility{ Visibility::kAlways };
	float      keyPressShowTime{ 3.0f };  // Visibility::kKeyPress: seconds the bar stays after the key is let go
	bool       fadeOutOfCombat{ false };
	float      fadedOpacity{ 0.35f };
	bool       showEmptySlots{ true };
	bool       showKeyLabels{ true };
	bool       showPageName{ true };
	bool       showCooldownText{ true };
	bool       cooldownReadyGlow{ true };  // a slot glows for a moment when its cooldown ends
	bool       showItemCount{ true };
	bool       showInMenus{ true };  // show the bar in the magic / inventory / favorites menu for binding
	bool       menuPosition{ false };  // in those menus the bars sit where the menu* settings say
	Anchor     menuAnchor{ Anchor::kBottom };
	float      menuOffsetX{ 0.0f };
	float      menuOffsetY{ -100.0f };
	Anchor     menuReadyAnchor{ Anchor::kBottomLeft };
	float      menuReadyOffsetX{ 60.0f };
	float      menuReadyOffsetY{ -110.0f };
	IconStyle  iconStyle{ IconStyle::kOwn };
	bool       spellHotbar2Icons{ true };  // icon packs made for SpellHotbar2 (Data\SKSE\Plugins\SpellHotbar\images) win over ours
	bool       magicMenuIcons{ false };    // spells, powers and shouts show their bar picture in SkyUI's Magic menu (MagicMenuIcons)
	BarColors  colors{};

	// keys
	std::array<std::uint32_t, kMaxSlots>      slotKeys{ 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D };
	// key combos for slots (for controllers): a slot with a first key only works while that key is held (LT + D-pad up)
	bool                                      slotCombos{ false };
	std::array<std::uint32_t, kMaxSlots>      slotFirstKeys{};  // 0 = the slot key alone
	std::array<std::uint32_t, kModifierCount> modifierKeys{ 0x2A, 0x1D, 0x38 };
	std::array<bool, kModifierCount>          modifierEnabled{ false, false, false };
	std::array<bool, kModifierCount>          modifierToggle{ false, false, false };  // one press switches to the extra bar and back, instead of holding
	// key combo mode (with modifierToggle): the press only switches while modifierComboKeys is held (LB + D-pad left)
	std::array<bool, kModifierCount>          modifierCombo{ false, false, false };
	std::array<std::uint32_t, kModifierCount> modifierComboKeys{ 0x2A, 0x2A, 0x2A };  // LShift
	bool                                      mainBarKeyEnabled{ false };  // the main bar (slot keys + bar) is closed until its key opens it
	MainBarKeyMode                            mainBarKeyMode{ MainBarKeyMode::kPress };
	std::uint32_t                             mainBarKey{ 0x23 };          // H
	std::uint32_t                             mainBarModifier{ 0x2A };     // key combo mode: held while pressing mainBarKey (LShift)
	// slot picking (for controllers): while pickKey is held, previous / next move a cursor over the bar's slots, the
	// bar keys switch between the main and extra bars, the use key uses the picked slot. Gamepad codes by default.
	bool                                      pickEnabled{ false };
	std::uint32_t                             pickKey{ 0x112 };         // LB
	std::uint32_t                             pickPrevKey{ 0x10C };     // DPad Left
	std::uint32_t                             pickNextKey{ 0x10D };     // DPad Right
	std::uint32_t                             pickUseKey{ 0x114 };      // A
	std::uint32_t                             pickPrevBarKey{ 0x10A };  // DPad Up
	std::uint32_t                             pickNextBarKey{ 0x10B };  // DPad Down
	bool                                      blockGameInput{ true };  // hotbar keys don't reach the game (vanilla hotkeys 1-8 etc.)
	bool                                      onlyWhileSneaking{ false };  // outside of sneak the hotbar keys are the game's
	bool                                      aimAtCrosshair{ true };      // aimed spells fly to the crosshair, not the combat target
	bool                                      individualShoutCooldowns{ false };  // each shout its own cooldown instead of the game's shared one
	bool                                      castDuringAttacks{ false };  // a hotbar cast during a weapon attack stops the attack
	bool                                      unfavoriteRemoves{ true };   // unfavoriting something takes it off the bar, like a vanilla hotkey
	bool                                      gearSets{ false };           // binding a weapon / armor on a slot of that kind adds it to the slot's set
	bool                                      bindInFavorites{ true };     // slot keys bind in the Favorites menu (off: they set the game's hotkeys there)
	// the bar starts closed in the inventory / magic / favorites menu: slot keys there are the game's (and other mods')
	// until menuBarKey opens it for binding
	bool                                      menuBarKeyEnabled{ false };
	std::uint32_t                             menuBarKey{ 0x23 };          // H

	// what slot keys do
	KeyMode       keyMode{ KeyMode::kCast };
	std::uint32_t castKey{ 0x2F };    // Oblivion style: casts the picked spell (V)
	std::uint32_t potionKey{ 0x30 };  // Oblivion style: uses the picked potion (B)

	// Oblivion style "ready" slots: picked spell, picked potion, current power
	Anchor readyAnchor{ Anchor::kBottomLeft };
	float  readyOffsetX{ 60.0f };
	float  readyOffsetY{ -110.0f };
	bool   readyShowPower{ true };
	bool   readyVertical{ false };
	bool   readyHideMainBar{ true };  // main bar only shows while picking (slot key pressed, extra bar held), in menus and in the settings
};

namespace Config
{
	Settings& Get();

	// Lock shared by input, update, HUD and menu code
	std::recursive_mutex& Lock();

	// Data\SKSE\Plugins\SpellHotbarNG: settings, profiles and everything the mod writes (Mod Organizer 2: overwrite folder)
	std::filesystem::path DataDir();

	void Load();
	void Save();
	void MarkDirty();
	void SaveIfDirty();
	void ResetToDefaults();
	void Validate(Settings& a_settings);

	json ToJson(const Settings& a_settings);
	void FromJson(const json& a_json, Settings& a_settings);

	const char* PageName(Page a_page);

	// JSON files (comments allowed when reading); errors are logged
	std::optional<json> ReadJsonFile(const std::filesystem::path& a_path);
	bool                WriteJsonFile(const std::filesystem::path& a_path, const json& a_json);
}

namespace Profiles
{
	struct Entry
	{
		std::string           name;
		std::filesystem::path path;
	};

	// Data\SKSE\Plugins\SpellHotbarNG\profiles. Under Mod Organizer 2 new files there land in the overwrite folder.
	std::filesystem::path Dir();

	std::vector<Entry> List();
	bool               Save(const std::string& a_name, bool a_includeBindings);
	bool               Load(const Entry& a_entry, bool a_loadBindings);
	bool               Delete(const Entry& a_entry);
}
