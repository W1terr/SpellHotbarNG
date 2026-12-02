#include "core/Records.h"

namespace Records
{
	namespace
	{
		std::mutex                           lock;
		std::unordered_map<RE::FormID, bool> hasScript;

		constexpr std::uint32_t Tag(const char (&a_text)[5])
		{
			return static_cast<std::uint32_t>(a_text[0]) | static_cast<std::uint32_t>(a_text[1]) << 8 |
			       static_cast<std::uint32_t>(a_text[2]) << 16 | static_cast<std::uint32_t>(a_text[3]) << 24;
		}

		constexpr std::uint32_t kCompressed = 0x40000;

		// a record header, or a group header (size includes the header, `flags` = label, `formID` = group type)
		struct Header
		{
			std::uint32_t type;
			std::uint32_t size;
			std::uint32_t flags;
			std::uint32_t formID;
			std::uint32_t vcInfo;
			std::uint32_t version;
		};
		static_assert(sizeof(Header) == 24);

		// The form id as written in a_file: high byte = index in its masters (the file itself after them)
		struct RawID
		{
			std::uint32_t index;
			std::uint32_t local;
			std::uint32_t mask;

			[[nodiscard]] bool Matches(std::uint32_t a_raw) const { return (a_raw >> 24) == index && (a_raw & mask) == local; }
		};

		std::optional<RawID> RawIDIn(const RE::TESForm* a_form, const RE::TESFile* a_file)
		{
			const auto origin = a_form->GetFile(0);
			if (!origin) {
				return std::nullopt;
			}
			RawID id{ a_file->masterCount, 0, 0xFFFFFF };
			if (origin != a_file) {
				id.index = UINT32_MAX;
				for (std::uint32_t i = 0; a_file->masterPtrs && i < a_file->masterCount; ++i) {
					if (a_file->masterPtrs[i] == origin) {
						id.index = i;
					}
				}
				if (id.index == UINT32_MAX) {
					return std::nullopt;
				}
			}
			if (origin->IsLight()) {
				id.mask = 0xFFF;
			}
			id.local = a_form->GetFormID() & id.mask;
			return id;
		}

		// VMAD with at least one script among the record's fields
		bool HasScriptField(const std::vector<char>& a_data)
		{
			std::size_t   at = 0;
			std::uint32_t bigSize = 0;
			while (at + 6 <= a_data.size()) {
				std::uint32_t type = 0;
				std::uint16_t size = 0;
				std::memcpy(&type, a_data.data() + at, 4);
				std::memcpy(&size, a_data.data() + at + 4, 2);
				at += 6;
				std::size_t length = size;
				if (type == Tag("XXXX") && size == 4 && at + 4 <= a_data.size()) {
					std::memcpy(&bigSize, a_data.data() + at, 4);
					at += 4;
					continue;
				}
				if (bigSize) {
					length = std::exchange(bigSize, 0);
				}
				if (type == Tag("VMAD")) {
					std::uint16_t scripts = 0;
					if (length >= 6 && at + 6 <= a_data.size()) {
						std::memcpy(&scripts, a_data.data() + at + 4, 2);  // after version, object format
					}
					return scripts > 0;
				}
				at += length;
			}
			return false;
		}

		// nullopt: the file or record couldn't be read
		std::optional<bool> ReadHasScript(const RE::TESForm* a_form)
		{
			const auto file = a_form->GetFile(-1);  // the winning record
			const auto id = file ? RawIDIn(a_form, file) : std::nullopt;
			if (!id) {
				return std::nullopt;
			}
			const auto    group = a_form->Is(RE::FormType::Misc) ? Tag("MISC") : 0;
			std::ifstream in(std::filesystem::path("Data") / std::string(file->GetFilename()), std::ios::binary);
			Header        header{};
			if (!group || !in.read(reinterpret_cast<char*>(&header), sizeof(header)) || header.type != Tag("TES4")) {
				return std::nullopt;
			}
			in.seekg(header.size, std::ios::cur);
			while (in.read(reinterpret_cast<char*>(&header), sizeof(header))) {
				if (header.type != Tag("GRUP") || header.size < sizeof(header)) {
					return std::nullopt;
				}
				if (header.flags != group) {
					in.seekg(header.size - sizeof(header), std::ios::cur);
					continue;
				}
				const std::streamoff end = static_cast<std::streamoff>(in.tellg()) + static_cast<std::streamoff>(header.size - sizeof(header));
				Header     record{};
				while (in.tellg() < end && in.read(reinterpret_cast<char*>(&record), sizeof(record))) {
					if (record.type == Tag("GRUP")) {
						in.seekg(record.size - sizeof(record), std::ios::cur);
						continue;
					}
					if (!id->Matches(record.formID)) {
						in.seekg(record.size, std::ios::cur);
						continue;
					}
					if (record.flags & kCompressed) {
						return std::nullopt;  // zlib packed: not read
					}
					std::vector<char> data(record.size);
					if (!in.read(data.data(), record.size)) {
						return std::nullopt;
					}
					return HasScriptField(data);
				}
				return std::nullopt;  // not in its winning file?
			}
			return std::nullopt;
		}
	}

	bool HasScript(const RE::TESForm* a_form)
	{
		if (!a_form) {
			return false;
		}
		std::scoped_lock guard(lock);
		if (const auto found = hasScript.find(a_form->GetFormID()); found != hasScript.end()) {
			return found->second;
		}
		const auto read = ReadHasScript(a_form);
		const auto file = a_form->GetFile(-1);
		if (read) {
			logs::info("{} [{:08X}] ({}): {}", a_form->GetName(), a_form->GetFormID(), file ? file->GetFilename() : "?"sv,
				*read ? "has a script" : "no script, does nothing when used");
		} else {
			logs::warn("{} [{:08X}]: couldn't read its record, taken as usable", a_form->GetName(), a_form->GetFormID());
		}
		return hasScript[a_form->GetFormID()] = read.value_or(true);
	}
}
