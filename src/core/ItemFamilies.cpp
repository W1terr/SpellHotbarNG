#include "core/ItemFamilies.h"

#include "core/Util.h"

namespace ItemFamilies
{
	namespace
	{
		struct Member
		{
			RE::AlchemyItem* item;
			int              fill;  // n of "n/m"
		};
		using Family = std::vector<Member>;  // fullest first

		std::unordered_map<RE::FormID, std::shared_ptr<const Family>> families;

		bool IsDigit(char a_char) { return a_char >= '0' && a_char <= '9'; }

		// "Waterskin 2/3" / "Waterskin (2/3)" -> { "waterskin|3", 2 }; nullopt without a fill at the end
		std::optional<std::pair<std::string, int>> ParseName(std::string_view a_name)
		{
			auto text = Util::Trim(a_name);
			if (!text.empty() && text.back() == ')') {
				text.remove_suffix(1);
			}
			auto readNumber = [&](int& a_out) {
				std::size_t digits = 0;
				while (digits < text.size() && IsDigit(text[text.size() - 1 - digits])) {
					++digits;
				}
				if (digits == 0 || digits > 3) {
					return false;
				}
				std::from_chars(text.data() + text.size() - digits, text.data() + text.size(), a_out);
				text.remove_suffix(digits);
				text = Util::Trim(text);
				return true;
			};
			int full = 0, fill = 0;
			if (!readNumber(full) || text.empty() || text.back() != '/') {
				return std::nullopt;
			}
			text.remove_suffix(1);
			text = Util::Trim(text);
			if (!readNumber(fill) || full <= 0 || fill > full) {
				return std::nullopt;
			}
			if (!text.empty() && text.back() == '(') {
				text.remove_suffix(1);
			}
			text = Util::Trim(text);
			while (!text.empty() && (text.back() == ',' || text.back() == '-' || text.back() == ':')) {
				text.remove_suffix(1);
				text = Util::Trim(text);
			}
			if (text.empty()) {
				return std::nullopt;
			}
			return std::pair{ std::format("{}|{}", Util::ToLower(text), full), fill };
		}

		int Count(RE::TESBoundObject* a_object)
		{
			const auto player = Util::Player();
			const auto changes = player ? player->GetInventoryChanges() : nullptr;
			return changes ? changes->GetItemCount(a_object) : 0;
		}
	}

	void Build()
	{
		families.clear();
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) {
			return;
		}
		std::map<std::string, Family> byName;
		for (const auto item : data->GetFormArray<RE::AlchemyItem>()) {
			if (const auto parsed = item ? ParseName(item->GetName()) : std::nullopt) {
				byName[parsed->first].push_back({ item, parsed->second });
			}
		}
		int count = 0;
		for (auto& [name, members] : byName) {
			if (members.size() < 2) {
				continue;
			}
			std::ranges::stable_sort(members, std::greater{}, &Member::fill);
			const auto family = std::make_shared<const Family>(std::move(members));
			for (const auto& member : *family) {
				families[member.item->GetFormID()] = family;
			}
			logs::info("Item family: {} ({} items)", family->front().item->GetName(), family->size());
			++count;
		}
		logs::info("{} item families (drinks used up step by step)", count);
	}

	RE::TESForm* Resolve(RE::TESForm* a_bound)
	{
		if (!a_bound || families.empty() || !a_bound->Is(RE::FormType::AlchemyItem)) {
			return a_bound;
		}
		const auto found = families.find(a_bound->GetFormID());
		if (found == families.end() || Count(a_bound->As<RE::AlchemyItem>()) > 0) {
			return a_bound;
		}
		for (const auto& member : *found->second) {
			if (Count(member.item) > 0) {
				return member.item;
			}
		}
		return a_bound;
	}
}
