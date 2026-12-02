#pragma once

// Potions / drinks that change into another item as they're used up, named "<name> <n>/<m>": SunHelm's
// "Waterskin 3/3" becomes "Waterskin 2/3" when drunk from. A slot holding one of them keeps working with the others.
namespace ItemFamilies
{
	// Groups the loaded potions by name. Call at kDataLoaded.
	void Build();

	// The item a slot holding a_bound uses: a_bound while the player has it, else the fullest other one of its family
	// the player has; a_bound for everything else
	RE::TESForm* Resolve(RE::TESForm* a_bound);
}
