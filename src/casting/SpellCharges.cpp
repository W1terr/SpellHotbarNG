#include "casting/SpellCharges.h"

#include "core/Config.h"
#include "core/Util.h"

namespace SpellCharges
{
	namespace
	{
		struct Message
		{
			int              at{ 0 };
			RE::BGSMessage*  message{ nullptr };
			bool             interruptCast{ false };
		};

		struct Rule
		{
			std::string          name;
			RE::EffectSetting*   activeEffect{ nullptr };
			RE::TESGlobal*       counter{ nullptr };
			std::vector<Message> messages;
			RE::TESGlobal*       healthDamagePerMissingCharge{ nullptr };
		};

		std::vector<Rule> rules;

		struct ScriptRule
		{
			std::string        name;
			RE::EffectSetting* activeEffect{ nullptr };
			RE::BSFixedString  script;
			RE::BSFixedString  onCast;
			RE::BSFixedString  stopEvent;  // empty: none
		};

		std::vector<ScriptRule> scriptRules;

		template <class T>
		T* LookupForm(const std::string& a_plugin, const json& a_id)
		{
			if (!a_id.is_string()) {
				return nullptr;
			}
			const auto        text = a_id.get<std::string>();
			RE::FormID        local = 0;
			const std::string_view digits = text.starts_with("0x") || text.starts_with("0X") ? std::string_view(text).substr(2) : std::string_view(text);
			if (std::from_chars(digits.data(), digits.data() + digits.size(), local, 16).ec != std::errc{}) {
				return nullptr;
			}
			const auto dataHandler = RE::TESDataHandler::GetSingleton();
			return dataHandler ? dataHandler->LookupForm<T>(local, a_plugin) : nullptr;
		}

		void ShowMessage(RE::BGSMessage* a_message)
		{
			RE::BSString text;
			a_message->GetDescription(text, a_message);
			if (text.empty()) {
				return;
			}
			if (a_message->flags.all(RE::BGSMessage::MessageFlag::kMessageBox)) {
				RE::DebugMessageBox(text.c_str());
			} else {
				RE::SendHUDMessage::ShowHUDMessage(text.c_str());
			}
		}

		// The player's active effect of this base effect whose conditions currently pass (its script gets events), nullptr
		// if none. HasMagicEffect also finds effects switched off by their conditions: Ordinator's Vancian and blood magic
		// effects sit on the same ability (charges left > 0 / <= 0), so both counted every cast.
		RE::ActiveEffect* ActiveEffectOf(RE::PlayerCharacter* a_player, const RE::EffectSetting* a_effect)
		{
			const auto list = a_player->AsMagicTarget()->GetActiveEffectList();
			if (!list) {
				return nullptr;
			}
			using Flag = RE::ActiveEffect::Flag;
			for (const auto active : *list) {
				if (active && active->GetBaseObject() == a_effect && active->flags.none(Flag::kInactive, Flag::kDispelled)) {
					return active;
				}
			}
			return nullptr;
		}

		bool IsEffectActive(RE::PlayerCharacter* a_player, const RE::EffectSetting* a_effect)
		{
			return ActiveEffectOf(a_player, a_effect) != nullptr;
		}

		// Calls a function of the rule's script on the player's active effect (queued on the Papyrus VM)
		void CallScript(RE::PlayerCharacter* a_player, const ScriptRule& a_rule, const RE::BSFixedString& a_function, RE::BSScript::IFunctionArguments* a_args)
		{
			std::unique_ptr<RE::BSScript::IFunctionArguments> args(a_args);
			const auto                                        active = ActiveEffectOf(a_player, a_rule.activeEffect);
			const auto                                        vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto                                        policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!active || !policy) {
				return;
			}
			const auto handle = policy->GetHandleForObject(RE::ActiveEffect::VMTYPEID, active);
			if (handle == policy->EmptyHandle()) {
				return;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
			if (!vm->DispatchMethodCall2(handle, a_rule.script, a_function, args.release(), callback)) {
				logs::warn("Compatibility {}: couldn't call {}.{}", a_rule.name, a_rule.script.c_str(), a_function.c_str());
			}
		}

		// one counted cast, like the perk's OnSpellCast: returns true if it interrupts
		bool CountCast(const Rule& a_rule, RE::PlayerCharacter* a_player)
		{
			a_rule.counter->value -= 1.0f;
			const int left = static_cast<int>(a_rule.counter->value);
			bool      interrupt = false;
			for (const auto& message : a_rule.messages) {
				if (left == message.at) {
					if (message.message) {
						ShowMessage(message.message);
					}
					interrupt |= message.interruptCast;
				}
			}
			if (a_rule.healthDamagePerMissingCharge) {
				const float damage = static_cast<float>(-left) * a_rule.healthDamagePerMissingCharge->value;
				if (damage > 0.0f) {
					a_player->AsActorValueOwner()->DamageActorValue(RE::ActorValue::kHealth, damage);
				}
			}
			return interrupt;
		}
	}

	void Load()
	{
		rules.clear();
		scriptRules.clear();
		std::error_code ec;
		const auto      dir = Config::DataDir() / "compat";
		if (!std::filesystem::is_directory(dir, ec)) {
			return;
		}
		for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
			if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") {
				continue;
			}
			try {
				std::ifstream file(entry.path());
				const auto    j = json::parse(file, nullptr, true, true);
				const auto    name = j.value("name", Util::ToUtf8(entry.path().stem()));
				for (const auto& item : j.value("spellCharges", json::array())) {
					const auto plugin = item.value("plugin", "");
					Rule       rule{ .name = name };
					rule.activeEffect = LookupForm<RE::EffectSetting>(plugin, item.value("activeEffect", json()));
					rule.counter = LookupForm<RE::TESGlobal>(plugin, item.value("counter", json()));
					if (!rule.activeEffect || !rule.counter) {
						logs::info("Compatibility {}: {} isn't loaded, skipped", name, plugin);
						continue;
					}
					for (const auto& message : item.value("messages", json::array())) {
						rule.messages.push_back({ message.value("at", 0), LookupForm<RE::BGSMessage>(plugin, message.value("message", json())),
							message.value("interruptCast", false) });
					}
					rule.healthDamagePerMissingCharge = LookupForm<RE::TESGlobal>(plugin, item.value("healthDamagePerMissingCharge", json()));
					rules.push_back(std::move(rule));
				}
				for (const auto& item : j.value("castScripts", json::array())) {
					const auto plugin = item.value("plugin", "");
					ScriptRule rule{ .name = name };
					rule.activeEffect = LookupForm<RE::EffectSetting>(plugin, item.value("activeEffect", json()));
					rule.script = item.value("script", "");
					rule.onCast = item.value("onCast", "");
					rule.stopEvent = item.value("stopEvent", "");
					if (!rule.activeEffect || rule.script.empty() || rule.onCast.empty()) {
						logs::info("Compatibility {}: {} isn't loaded, skipped", name, plugin);
						continue;
					}
					logs::info("Compatibility {}: hotbar casts call {}.{}", name, rule.script.c_str(), rule.onCast.c_str());
					scriptRules.push_back(std::move(rule));
				}
			} catch (const std::exception& e) {
				logs::error("Failed to read compatibility file {}: {}", Util::ToUtf8(entry.path()), e.what());
			}
		}
		for (const auto& rule : rules) {
			logs::info("Compatibility {}: hotbar casts count for {}", rule.name, rule.counter->GetFormEditorID());
		}
	}

	bool OnHotbarCast(RE::MagicItem* a_spell, int a_casts)
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto spell = a_spell ? a_spell->As<RE::SpellItem>() : nullptr;
		if ((rules.empty() && scriptRules.empty()) || !player || !spell || spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell) {
			return false;
		}
		for (const auto& rule : scriptRules) {
			for (int i = 0; i < a_casts; ++i) {
				CallScript(player, rule, rule.onCast, RE::MakeFunctionArguments(static_cast<RE::SpellItem*>(spell)));
			}
		}
		bool interrupt = false;
		for (const auto& rule : rules) {
			if (!IsEffectActive(player, rule.activeEffect)) {
				continue;
			}
			for (int i = 0; i < a_casts; ++i) {
				interrupt |= CountCast(rule, player);
			}
			logs::debug("Compatibility {}: {} left", rule.name, rule.counter->value);
		}
		return interrupt;
	}

	void OnHotbarChannelEnd(RE::MagicItem* a_spell)
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (scriptRules.empty() || !player || !a_spell || !a_spell->Is(RE::FormType::Spell)) {
			return;
		}
		for (const auto& rule : scriptRules) {
			if (!rule.stopEvent.empty()) {
				CallScript(player, rule, "OnAnimationEvent", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(player), RE::BSFixedString(rule.stopEvent)));
			}
		}
	}
}
