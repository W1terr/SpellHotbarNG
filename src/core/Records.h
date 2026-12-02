#pragma once

// Reads what the game doesn't keep after loading from a form's record in its plugin file
namespace Records
{
	// The form's winning record has a script attached (VMAD). A misc item with a script does something when it's
	// "equipped" from the inventory (OnEquipped: SunHelm's empty waterskin fills itself, a lute is played, ...); one
	// without does nothing. Read once per form; a record that can't be read counts as having one.
	bool HasScript(const RE::TESForm* a_form);
}
