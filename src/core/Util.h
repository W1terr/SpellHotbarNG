#pragma once

namespace Util
{
	inline RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

	// ASCII lower case (file names, ini sections, editor ids)
	std::string ToLower(std::string_view a_text);

	// without leading / trailing spaces, tabs and line breaks
	std::string_view Trim(std::string_view a_text);

	// Paths <-> UTF-8 text. path::string() / generic_string() throw for letters missing in the system code page (a
	// folder named in Chinese on an English Windows), so names from other mods' files go through these.
	std::filesystem::path FromUtf8(std::string_view a_text);
	std::string           ToUtf8(const std::filesystem::path& a_path);
	std::string           ToUtf8Generic(const std::filesystem::path& a_path);  // with / between folders

	// "Plugin.esp|0x00ABCD" <-> form id (0 / empty if the plugin is not loaded). Light plugins are supported.
	std::string ToPluginKey(RE::FormID a_form);
	RE::FormID  FromPluginKey(std::string_view a_key);

	// Lower case, spaces to underscores, some punctuation dropped (matches the icon file naming)
	std::string NormalizeName(std::string_view a_name);

	// The player is a werewolf / vampire lord / lich (or another transformation)
	bool InBeastForm();

	// Beast forms whose spells the bar casts through the game's own hand casting (BeastCast)
	enum class CastingForm
	{
		kNone,
		kVampireLord,  // Dawnguard
		kLich          // Undeath (its lich race has the dragon priest body)
	};
	CastingForm CurrentCastingForm();

	// A beast form the bar can't cast in (werewolf, other transformations)
	bool HotbarOffInBeastForm();

	// The player rides a horse (or a dragon), also while getting on / off: the hotbar is off meanwhile
	bool OnMount();

	// The player is in an OStim / SexLab scene (both put everyone in a scene into a faction of theirs; the scene's
	// controls need the keys). The factions are looked up once at kDataLoaded.
	void LoadSceneFactions();
	bool InScene();

	// Why the player can't do anything now, nullptr if they can: bleeding out (also essential down / unconscious /
	// restrained / dying), paralyzed, knocked down / ragdolled / getting up, in a kill move
	const char* Incapacitated();

	// A beast form without bar casting, riding, an OStim / SexLab scene or incapacitated: hotbar keys go to the game
	// and magic can't be used; the bar stays in view (hidden in scenes, Hud). Binding in menus stays possible while
	// riding.
	bool HotbarOff();
}
