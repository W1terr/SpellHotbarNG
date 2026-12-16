#include "casting/Actions.h"
#include "core/Bindings.h"
#include "core/Hotkeys.h"
#include "core/Config.h"
#include "core/GridInventory.h"
#include "ui/Framework.h"
#include "ui/Icons.h"
#include "core/Input.h"
#include "ui/ItemIcons.h"
#include "ui/MagicMenuIcons.h"
#include "core/Keys.h"
#include "core/Lang.h"
#include "core/Util.h"
#include "ui/UI.h"

namespace UI
{
	namespace
	{
		ImU32 Color(int r, int g, int b, float a)
		{
			return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f));
		}

		// a configured color with the bar opacity applied
		ImU32 Color(const RGBA& a_color, float a_alpha)
		{
			const auto channel = [](float a_value) { return static_cast<int>(std::clamp(a_value, 0.0f, 1.0f) * 255.0f + 0.5f); };
			return IM_COL32(channel(a_color[0]), channel(a_color[1]), channel(a_color[2]), channel(a_color[3] * a_alpha));
		}

		ImTextureID TextureOf(const Icons::Icon& a_icon)
		{
			return !a_icon.Valid() ? nullptr : a_icon.texture ? a_icon.texture : AtlasTexture(a_icon.atlas);
		}

		// the tint times the picture's own color (SkyUI icons are white pictures with a color)
		ImU32 IconTint(const Icons::Icon& a_icon, ImU32 a_tint)
		{
			if (a_icon.rgb == 0xFFFFFF) {
				return a_tint;
			}
			const auto channel = [&](int a_shift) { return ((a_tint >> a_shift) & 0xFF) * ((a_icon.rgb >> (16 - a_shift)) & 0xFF) / 255; };
			return IM_COL32(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT), (a_tint >> IM_COL32_A_SHIFT) & 0xFF);
		}

		void DrawIcon(ImDrawList* a_list, const Icons::Icon& a_icon, ImVec2 a_min, ImVec2 a_max, ImU32 a_tint)
		{
			if (const auto texture = TextureOf(a_icon)) {
				ImDrawListManager::AddImage(a_list, texture, a_min, a_max, ImVec2{ a_icon.u0, a_icon.v0 }, ImVec2{ a_icon.u1, a_icon.v1 }, IconTint(a_icon, a_tint));
			}
		}

		// ---- slot shapes ---------------------------------------------------------------------------------------------

		using Poly = std::vector<ImVec2>;

		constexpr float kPi = 3.14159265f;

		// Outline of a shape around (0, 0) that fills the square -1..1, clockwise on screen (y points down)
		const Poly& UnitShape(SlotShape a_shape)
		{
			static const auto shapes = [] {
				std::array<Poly, 5> out;
				const auto arc = [](Poly& a_poly, ImVec2 a_center, float a_radius, float a_from, float a_to, int a_steps) {
					for (int i = 0; i <= a_steps; ++i) {
						const float angle = a_from + (a_to - a_from) * static_cast<float>(i) / static_cast<float>(a_steps);
						a_poly.push_back({ a_center.x + a_radius * std::cos(angle), a_center.y + a_radius * std::sin(angle) });
					}
				};
				out[static_cast<int>(SlotShape::kSquare)] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
				constexpr float r = 0.35f;  // rounded square corners
				auto&           rounded = out[static_cast<int>(SlotShape::kRoundedSquare)];
				arc(rounded, { -1.0f + r, -1.0f + r }, r, kPi, kPi * 1.5f, 6);
				arc(rounded, { 1.0f - r, -1.0f + r }, r, kPi * 1.5f, kPi * 2.0f, 6);
				arc(rounded, { 1.0f - r, 1.0f - r }, r, 0.0f, kPi * 0.5f, 6);
				arc(rounded, { -1.0f + r, 1.0f - r }, r, kPi * 0.5f, kPi, 6);
				arc(out[static_cast<int>(SlotShape::kCircle)], { 0.0f, 0.0f }, 1.0f, 0.0f, kPi * 2.0f * 31.0f / 32.0f, 31);
				auto& hexagon = out[static_cast<int>(SlotShape::kHexagon)];  // a point at the top
				for (int i = 0; i < 6; ++i) {
					const float angle = -kPi * 0.5f + static_cast<float>(i) * kPi / 3.0f;
					hexagon.push_back({ std::cos(angle), std::sin(angle) });
				}
				out[static_cast<int>(SlotShape::kDiamond)] = { { 0.0f, -1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { -1.0f, 0.0f } };
				return out;
			}();
			return shapes[static_cast<int>(a_shape)];
		}

		Poly ShapeAt(SlotShape a_shape, ImVec2 a_center, float a_radius)
		{
			const auto& unit = UnitShape(a_shape);
			Poly        out;
			out.reserve(unit.size());
			for (const auto& point : unit) {
				out.push_back({ a_center.x + point.x * a_radius, a_center.y + point.y * a_radius });
			}
			return out;
		}

		// The picture cut to a convex outline: a fan of triangles from the center, the picture spread over a_min..a_max
		void DrawIconPoly(ImDrawList* a_list, const Icons::Icon& a_icon, const Poly& a_poly, ImVec2 a_min, ImVec2 a_max, ImU32 a_tint)
		{
			const auto texture = TextureOf(a_icon);
			if (!texture || a_poly.size() < 3) {
				return;
			}
			// one lookup instead of one per triangle (the framework's wrappers look the function up on every call)
			using quad_t = void (*)(ImDrawList*, const ImVec2, const ImVec2, const ImVec2, const ImVec2, const ImVec2, const ImVec2, const ImVec2,
				const ImVec2, ImU32);
			static const auto primQuadUV = GetMenuFrameworkFunction<quad_t>("ImDrawList_PrimQuadUV");
			if (!primQuadUV) {
				return;
			}
			const auto uv = [&](ImVec2 a_point) {
				return ImVec2{ a_icon.u0 + (a_icon.u1 - a_icon.u0) * (a_point.x - a_min.x) / (a_max.x - a_min.x),
					a_icon.v0 + (a_icon.v1 - a_icon.v0) * (a_point.y - a_min.y) / (a_max.y - a_min.y) };
			};
			// the fan's center: the corners' average is always inside a convex outline (also a gear set's cut part)
			ImVec2 center{ 0.0f, 0.0f };
			for (const auto& point : a_poly) {
				center.x += point.x / static_cast<float>(a_poly.size());
				center.y += point.y / static_cast<float>(a_poly.size());
			}
			const auto tint = IconTint(a_icon, a_tint);
			const auto   count = static_cast<int>(a_poly.size());
			ImDrawListManager::PushTextureID(a_list, texture);
			ImDrawListManager::PrimReserve(a_list, count * 6, count * 4);
			for (int i = 0; i < count; ++i) {
				const auto& a = a_poly[i];
				const auto& b = a_poly[(i + 1) % count];
				primQuadUV(a_list, center, center, a, b, uv(center), uv(center), uv(a), uv(b), tint);
			}
			ImDrawListManager::PopTextureID(a_list);
		}

		void Outline(ImDrawList* a_list, const Poly& a_poly, ImU32 a_color, float a_thickness)
		{
			ImDrawListManager::AddPolyline(a_list, a_poly.data(), static_cast<int>(a_poly.size()), a_color, ImDrawFlags_Closed, a_thickness);
		}

		float Cross(ImVec2 a_a, ImVec2 a_b)
		{
			return a_a.x * a_b.y - a_a.y * a_b.x;
		}

		// The part of a convex outline below a_y
		Poly ClipBelow(const Poly& a_poly, float a_y)
		{
			Poly out;
			for (std::size_t i = 0; i < a_poly.size(); ++i) {
				const auto& a = a_poly[i];
				const auto& b = a_poly[(i + 1) % a_poly.size()];
				if (a.y >= a_y) {
					out.push_back(a);
				}
				if ((a.y >= a_y) != (b.y >= a_y)) {
					const float t = (a_y - a.y) / (b.y - a.y);
					out.push_back({ a.x + (b.x - a.x) * t, a_y });
				}
			}
			return out;
		}

		// The part of a convex outline inside the rectangle a_min..a_max
		Poly ClipToRect(Poly a_poly, ImVec2 a_min, ImVec2 a_max)
		{
			// keeps the side of x (a_axis 0) / y (1) = a_value where the coordinate is >= it (a_above) or <= it
			const auto clip = [](const Poly& a_in, int a_axis, float a_value, bool a_above) {
				const auto coord = [&](ImVec2 a_point) { return a_axis == 0 ? a_point.x : a_point.y; };
				const auto inside = [&](ImVec2 a_point) { return a_above ? coord(a_point) >= a_value : coord(a_point) <= a_value; };
				Poly       out;
				for (std::size_t i = 0; i < a_in.size(); ++i) {
					const auto& a = a_in[i];
					const auto& b = a_in[(i + 1) % a_in.size()];
					if (inside(a)) {
						out.push_back(a);
					}
					if (inside(a) != inside(b)) {
						const float t = (a_value - coord(a)) / (coord(b) - coord(a));
						out.push_back({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t });
					}
				}
				return out;
			};
			a_poly = clip(a_poly, 0, a_min.x, true);
			a_poly = clip(a_poly, 0, a_max.x, false);
			a_poly = clip(a_poly, 1, a_min.y, true);
			return clip(a_poly, 1, a_max.y, false);
		}

		// Where a ray from a_center (inside the outline) at a_angle leaves the outline
		ImVec2 Boundary(const Poly& a_poly, ImVec2 a_center, float a_angle)
		{
			const ImVec2 dir{ std::cos(a_angle), std::sin(a_angle) };
			float        best = 0.0f;
			for (std::size_t i = 0; i < a_poly.size(); ++i) {
				const auto&  a = a_poly[i];
				const auto&  b = a_poly[(i + 1) % a_poly.size()];
				const ImVec2 edge{ b.x - a.x, b.y - a.y };
				const float  denom = Cross(dir, edge);
				if (std::abs(denom) < 1e-6f) {
					continue;
				}
				const ImVec2 w{ a.x - a_center.x, a.y - a_center.y };
				const float  t = Cross(w, edge) / denom;
				const float  along = Cross(w, dir) / denom;
				if (t >= 0.0f && along >= -1e-4f && along <= 1.0f + 1e-4f) {
					best = std::max(best, t);
				}
			}
			return { a_center.x + dir.x * best, a_center.y + dir.y * best };
		}

		// Cooldown like a clock: the part still to wait, a_fraction of a full turn ending at 12 o'clock
		void FillSweep(ImDrawList* a_list, const Poly& a_poly, ImVec2 a_center, float a_fraction, ImU32 a_color)
		{
			constexpr float kTop = -kPi * 0.5f;
			const float     from = kTop + (1.0f - a_fraction) * 2.0f * kPi;
			const float     to = kTop + 2.0f * kPi;
			// evenly spread angles plus the outline's corners in between, so straight edges keep their corners
			std::vector<float> angles;
			const int          steps = std::max(2, static_cast<int>(48.0f * a_fraction));
			for (int i = 0; i <= steps; ++i) {
				angles.push_back(from + (to - from) * static_cast<float>(i) / static_cast<float>(steps));
			}
			for (const auto& point : a_poly) {
				float angle = std::atan2(point.y - a_center.y, point.x - a_center.x);
				while (angle < from) {
					angle += 2.0f * kPi;
				}
				if (angle < to) {
					angles.push_back(angle);
				}
			}
			std::ranges::sort(angles);
			Poly fan{ a_center };
			for (const float angle : angles) {
				fan.push_back(Boundary(a_poly, a_center, angle));
			}
			ImDrawListManager::AddConcavePolyFilled(a_list, fan.data(), static_cast<int>(fan.size()), a_color);
		}

		// text with a dark outline, a_alpha fades the outline along with the text
		void DrawText(ImDrawList* a_list, float a_size, ImVec2 a_pos, const char* a_text, const RGBA& a_color, float a_alpha)
		{
			const auto  font = GetFont();
			const auto  shadow = Color(0, 0, 0, a_alpha * a_color[3] * 0.9f);
			const float o = std::max(1.0f, a_size / 14.0f);
			for (const auto& d : { ImVec2{ -o, 0 }, ImVec2{ o, 0 }, ImVec2{ 0, -o }, ImVec2{ 0, o } }) {
				ImDrawListManager::AddText(a_list, font, a_size, ImVec2{ a_pos.x + d.x, a_pos.y + d.y }, shadow, a_text);
			}
			ImDrawListManager::AddText(a_list, font, a_size, a_pos, Color(a_color, a_alpha), a_text);
		}

		void DrawText(ImDrawList* a_list, float a_size, ImVec2 a_pos, const std::string& a_text, const RGBA& a_color, float a_alpha)
		{
			DrawText(a_list, a_size, a_pos, a_text.c_str(), a_color, a_alpha);
		}

		ImVec2 TextSize(float a_size, const std::string& a_text)
		{
			const auto base = CalcTextSize(a_text.c_str());
			const float scale = a_size / std::max(1.0f, GetFontSize());
			return { base.x * scale, base.y * scale };
		}

		bool MenuOpen(std::string_view a_name)
		{
			return RE::UI::GetSingleton()->IsMenuOpen(a_name);
		}

		// Whether the bar should be drawn, and in which state. nullopt = hidden right away (menus, loading, paused);
		// visible = false fades it out (visibility setting: combat / weapon drawn).
		struct Context
		{
			bool  bindMenu{ false };
			bool  preview{ false };  // settings window open
			bool  visible{ true };
			float alpha{ 1.0f };
		};

		// Show / hide animation: fade plus a short slide in from the screen edge the bar is anchored to
		constexpr float kFadeInTime = 0.25f;
		constexpr float kFadeOutTime = 0.3f;
		constexpr float kOpacityTime = 0.3f;    // faded <-> full opacity (fade out of combat)
		constexpr float kSlideDistance = 14.0f;  // pixels at 1080p

		constexpr float kPeekTime = 1.5f;        // Oblivion style: the hidden main bar stays this long after a slot key
		constexpr float kCooldownTextMinTotal = 2.0f;  // cooldowns at least this long show their seconds

		float                                 shown{ 0.0f };      // 0 hidden .. 1 fully shown
		float                                 mainShown{ 0.0f };  // same for the main bar alone (Oblivion style hides it)
		float                                 opacity{ 0.0f };  // animated bar opacity
		std::chrono::steady_clock::time_point lastFrame{};

		// A cooldown of kCooldownTextMinTotal or more that ended: the slot glows for a moment. The short wait after every
		// cast doesn't count. Watched for every bound form, so a bar shown again later doesn't miss it.
		constexpr float kReadyGlowTime = 0.6f;
		constexpr float kReadyGlowRise = 0.1f;

		std::unordered_map<RE::FormID, bool>                                  cooling;
		std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> readyAt;

		void WatchCooldowns(const Settings& a_settings, std::chrono::steady_clock::time_point a_now)
		{
			const auto ui = RE::UI::GetSingleton();
			// a loaded save brings other cooldowns: no glow for the ones that are simply gone
			if (!a_settings.cooldownReadyGlow || !ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
				cooling.clear();
				readyAt.clear();
				return;
			}
			const auto watch = [&](RE::TESForm* a_form) {
				if (!a_form) {
					return;
				}
				const auto [remaining, total] = Actions::Cooldown(a_form);
				auto& was = cooling[a_form->GetFormID()];
				if (was && remaining <= 0.0f) {
					readyAt[a_form->GetFormID()] = a_now;
				}
				was = remaining > 0.0f && total >= kCooldownTextMinTotal;
			};
			for (const auto page : Bindings::AllPages()) {
				for (int slot = 0; slot < a_settings.slotCount; ++slot) {
					watch(Bindings::GetForm(page, slot));
				}
			}
			watch(Bindings::GetForm(Page::kMain, kReadySpellSlot));
			watch(Bindings::GetForm(Page::kMain, kReadyPotionSlot));
		}

		// 0..1 strength of a form's ready glow: a quick rise, then it fades out
		float ReadyGlow(const RE::TESForm* a_form)
		{
			const auto it = readyAt.find(a_form->GetFormID());
			if (it == readyAt.end()) {
				return 0.0f;
			}
			const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - it->second).count();
			if (t >= kReadyGlowTime) {
				readyAt.erase(it);
				return 0.0f;
			}
			const float fade = t < kReadyGlowRise ? t / kReadyGlowRise : 1.0f - (t - kReadyGlowRise) / (kReadyGlowTime - kReadyGlowRise);
			return fade * fade * (3.0f - 2.0f * fade);
		}

		float Approach(float a_value, float a_target, float a_step)
		{
			return a_value < a_target ? std::min(a_value + a_step, a_target) : std::max(a_value - a_step, a_target);
		}

		float SmoothStep(float a_t)
		{
			return a_t * a_t * (3.0f - 2.0f * a_t);
		}

		std::optional<Context> GetContext()
		{
			const auto  ui = RE::UI::GetSingleton();
			const auto  player = RE::PlayerCharacter::GetSingleton();
			const auto& settings = Config::Get();
			if (!ui || !player || !player->Is3DLoaded() || Icons::AtlasCount() == 0) {
				return std::nullopt;
			}
			// (a book read from the inventory opens over the Inventory menu, which would show the bar for binding)
			if (MenuOpen(RE::MainMenu::MENU_NAME) || MenuOpen(RE::LoadingMenu::MENU_NAME) || MenuOpen(RE::FaderMenu::MENU_NAME) ||
				MenuOpen(RE::RaceSexMenu::MENU_NAME) || MenuOpen(RE::BookMenu::MENU_NAME)) {
				return std::nullopt;
			}
			// never over another inventory: looting a corpse / chest, pickpocketing, trading, giving (these menus stay
			// unpaused with Skyrim Souls; Grid Inventory shows them in its own window)
			if (MenuOpen(RE::ContainerMenu::MENU_NAME) || MenuOpen(RE::BarterMenu::MENU_NAME) || MenuOpen(RE::GiftMenu::MENU_NAME) ||
				GridInventory::PartnerOpen()) {
				return std::nullopt;
			}

			Context ctx;
			ctx.preview = IsBlockingWindowOpen();
			if (Input::InBindMenu() && !Input::MenuBarOpen()) {
				return std::nullopt;  // closed until the menu bar key opens it
			}
			ctx.bindMenu = settings.showInMenus && Input::InBindMenu();

			if (!ctx.preview && !ctx.bindMenu) {
				if (!ui->IsShowingMenus() || ui->GameIsPaused()) {
					return std::nullopt;
				}
				// another mod hid the game's HUD (e.g. a menu of its own over the screen): the bar goes with it
				if (const auto hud = ui->GetMenu(RE::HUDMenu::MENU_NAME); hud && hud->uiMovie && !hud->uiMovie->GetVisible()) {
					return std::nullopt;
				}
				// (the Tween menu on Tab and the skills menu hide the game's HUD; unpaused with Skyrim Souls)
				if (MenuOpen(RE::DialogueMenu::MENU_NAME) || MenuOpen(RE::MapMenu::MENU_NAME) || MenuOpen(RE::LockpickingMenu::MENU_NAME) ||
					MenuOpen(RE::Console::MENU_NAME) || MenuOpen(RE::FavoritesMenu::MENU_NAME) || MenuOpen(RE::CraftingMenu::MENU_NAME) ||
					MenuOpen(RE::TweenMenu::MENU_NAME) || MenuOpen(RE::StatsMenu::MENU_NAME) || Util::InScene()) {
					return std::nullopt;
				}

				const bool combat = player->IsInCombat();
				const bool drawn = player->AsActorState()->IsWeaponDrawn();
				// beast form and riding (Util::HotbarOff) don't hide the bar: it stays in view, only its keys are off
				switch (settings.visibility) {
				case Visibility::kNever:
					ctx.visible = false;
					break;
				case Visibility::kCombat:
					ctx.visible = combat;
					break;
				case Visibility::kWeaponDrawn:
					ctx.visible = drawn;
					break;
				case Visibility::kCombatOrWeaponDrawn:
					ctx.visible = combat || drawn;
					break;
				case Visibility::kSneaking:
					ctx.visible = player->AsActorState()->IsSneaking();
					break;
				case Visibility::kKeyPress:
					// also while a hotbar spell charges / channels
					ctx.visible = Input::SinceHotbarKey() < settings.keyPressShowTime || Actions::CurrentCast().has_value();
					break;
				default:
					break;
				}
				// slot picking always shows the bar it picks on
				ctx.visible = ctx.visible || Input::PickedSlot().has_value();
				ctx.alpha = settings.fadeOutOfCombat && !combat ? settings.fadedOpacity : settings.opacity;
			} else {
				ctx.alpha = settings.opacity;
			}
			if (ctx.alpha <= 0.01f) {
				ctx.visible = false;
			}
			return ctx;
		}

		ImVec2 AnchorPoint(Anchor a_anchor, ImVec2 a_screen)
		{
			const int   idx = static_cast<int>(a_anchor);
			const float fx[] = { 0.0f, 0.5f, 1.0f };
			return { a_screen.x * fx[idx % 3], a_screen.y * fx[idx / 3] };
		}

		std::string ShortKeyName(std::uint32_t a_key)
		{
			return a_key == Keys::kNone ? std::string{} : Keys::Name(a_key);  // "-" is also the minus key's name
		}

		// Top left corner of a bar of the given size; a_slide moves it towards the screen edge it's anchored to
		ImVec2 Origin(Anchor a_anchor, float a_offsetX, float a_offsetY, ImVec2 a_size, ImVec2 a_screen, float a_scale, float a_slide)
		{
			const auto  anchor = AnchorPoint(a_anchor, a_screen);
			const int   idx = static_cast<int>(a_anchor);
			const float pivotX = (idx % 3) * 0.5f;
			const float pivotY = (idx / 3) * 0.5f;
			return { anchor.x - a_size.x * pivotX + a_offsetX * a_scale + (pivotX - 0.5f) * 2.0f * a_slide,
				anchor.y - a_size.y * pivotY + a_offsetY * a_scale + (pivotY - 0.5f) * 2.0f * a_slide };
		}

		// The game's Shout key, shown on the power slot of the Oblivion style ready slots
		std::uint32_t ShoutKey()
		{
			const auto controlMap = RE::ControlMap::GetSingleton();
			const auto userEvents = RE::UserEvents::GetSingleton();
			if (!controlMap || !userEvents) {
				return Keys::kNone;
			}
			const auto key = controlMap->GetMappedKey(userEvents->shout, RE::INPUT_DEVICE::kKeyboard);
			return key == 0xFF || key == static_cast<std::uint32_t>(-1) ? Keys::kNone : key;
		}

		// Everything slots are drawn with, worked out once per frame
		struct SlotStyle
		{
			ImDrawList* list{ nullptr };
			const BarColors* colors{ nullptr };
			bool        showCooldownText{ true };
			bool        readyGlow{ true };
			bool        showItemCount{ true };
			float       size{ 0.0f };
			float       alpha{ 1.0f };
			float       labelSize{ 0.0f };
			float       smallSize{ 0.0f };
			float       inset{ 0.0f };
			SlotShape     shape{ SlotShape::kSquare };
			CooldownStyle cooldownStyle{ CooldownStyle::kRising };
			Icons::Icon barEmpty;
			Icons::Icon barOverlay;
			Icons::Icon barHighlight;
			ImU32       white{};
			ImU32       frame{};
			ImU32       background{};
			ImU32       unavailable{};
			ImU32       noMagicka{};
			ImU32       equipped{};
			ImU32       cooldown{};
			ImU32       channel{};
			ImU32       charge{};
			ImU32       chargeBack{};
		};

		SlotStyle MakeStyle(const Settings& a_settings, float a_size, float a_alpha)
		{
			const auto& colors = a_settings.colors;
			SlotStyle   st;
			st.list = GetBackgroundDrawList();
			st.colors = &colors;
			st.showCooldownText = a_settings.showCooldownText;
			st.readyGlow = a_settings.cooldownReadyGlow;
			st.showItemCount = a_settings.showItemCount;
			st.size = a_size;
			st.alpha = a_alpha;
			st.labelSize = std::max(10.0f, a_size * 0.30f);
			st.smallSize = std::max(9.0f, a_size * 0.26f);
			st.shape = a_settings.slotShape;
			st.cooldownStyle = a_settings.cooldownStyle;
			// drawn shapes: the picture stays clear of the frame line
			st.inset = a_size * (st.shape == SlotShape::kSquare ? 0.06f : 0.08f);
			// slot frame: the Nordic UI style
			st.barEmpty = Icons::Named("BAR_EMPTY", true);
			st.barOverlay = Icons::Named("BAR_OVERLAY", true);
			st.barHighlight = Icons::Named("BAR_HIGHLIGHT");
			st.white = Color(255, 255, 255, a_alpha);
			st.frame = Color(colors.frame, a_alpha);
			st.background = Color(colors.slotBackground, a_alpha);
			st.unavailable = Color(110, 110, 110, a_alpha * 0.6f);
			st.noMagicka = Color(colors.noMagicka, a_alpha);
			st.equipped = Color(colors.equipped, a_alpha);
			st.cooldown = Color(colors.cooldown, a_alpha);
			st.channel = Color(colors.channeling, a_alpha);
			st.charge = Color(colors.chargeBar, a_alpha);
			st.chargeBack = Color(0, 0, 0, a_alpha * 0.7f);
			return st;
		}

		// frame line of the drawn shapes
		float BorderWidth(const SlotStyle& st)
		{
			return std::max(1.5f, st.size * 0.05f);
		}

		// The square of a slot's picture, and the outline the picture is cut to (Nordic frame: the square itself)
		struct SlotGeometry
		{
			ImVec2 center;
			ImVec2 iconMin;
			ImVec2 iconMax;
			Poly   icon;     // picture area
			Poly   outline;  // drawn shapes: frame line and background, empty for the Nordic frame
		};

		SlotGeometry Geometry(const SlotStyle& st, ImVec2 p0)
		{
			SlotGeometry g;
			const float  half = st.size * 0.5f;
			const float  iconHalf = half - st.inset;
			g.center = { p0.x + half, p0.y + half };
			g.iconMin = { g.center.x - iconHalf, g.center.y - iconHalf };
			g.iconMax = { g.center.x + iconHalf, g.center.y + iconHalf };
			g.icon = ShapeAt(st.shape, g.center, iconHalf);
			if (st.shape != SlotShape::kSquare) {
				g.outline = ShapeAt(st.shape, g.center, half - BorderWidth(st) * 0.5f);
			}
			return g;
		}

		// A highlight around the slot: the Nordic highlight texture, or a line along the shape (a_width: part of the size)
		void DrawHighlight(const SlotStyle& st, ImVec2 p0, const SlotGeometry& g, ImU32 a_color, float a_width)
		{
			if (st.shape == SlotShape::kSquare) {
				DrawIcon(st.list, st.barHighlight, p0, ImVec2{ p0.x + st.size, p0.y + st.size }, a_color);
			} else {
				Outline(st.list, ShapeAt(st.shape, g.center, st.size * 0.5f - st.inset * 0.5f), a_color, st.size * a_width);
			}
		}

		// A gear set's pictures in the slot's picture area: 2 on a diagonal (the second over the first's corner), 3 or 4
		// in a 2x2 grid (3: the third centered below). Drawn shapes cut each picture to the slot's outline.
		void DrawGearSet(const SlotStyle& st, const SlotGeometry& g, const std::vector<RE::TESForm*>& a_items)
		{
			using Cell = std::pair<ImVec2, ImVec2>;
			const std::size_t             count = std::min<std::size_t>(a_items.size(), kMaxGearSet);
			const float                   side = g.iconMax.x - g.iconMin.x;
			std::array<Cell, kMaxGearSet> cells{};
			if (count == 2) {
				const float cell = side * 0.62f;
				cells[0] = { g.iconMin, { g.iconMin.x + cell, g.iconMin.y + cell } };
				cells[1] = { { g.iconMax.x - cell, g.iconMax.y - cell }, g.iconMax };
			} else {
				const float gap = side * 0.04f;
				const float cell = (side - gap) * 0.5f;
				const auto  at = [&](float a_col, float a_row) {
					const ImVec2 min{ g.iconMin.x + a_col * (cell + gap), g.iconMin.y + a_row * (cell + gap) };
					return Cell{ min, { min.x + cell, min.y + cell } };
				};
				cells = { at(0.0f, 0.0f), at(1.0f, 0.0f), count == 3 ? at(0.5f, 1.0f) : at(0.0f, 1.0f), at(1.0f, 1.0f) };
			}

			for (std::size_t i = 0; i < count; ++i) {
				const auto [min, max] = cells[i];
				const auto icon = Icons::ForForm(a_items[i]);
				const auto tint = Actions::IsAvailable(a_items[i]) ? st.white : st.unavailable;
				const auto part = st.shape == SlotShape::kSquare ? Poly{ min, { max.x, min.y }, max, { min.x, max.y } } : ClipToRect(g.icon, min, max);
				if (st.shape == SlotShape::kSquare) {
					DrawIcon(st.list, icon, min, max, tint);
				} else {
					DrawIconPoly(st.list, icon, part, min, max, tint);
				}
				// the second of two lies over the first: a dark edge keeps them apart
				if (count == 2 && i == 1 && part.size() >= 3) {
					Outline(st.list, part, Color(0, 0, 0, st.alpha * 0.7f), std::max(1.0f, st.size * 0.03f));
				}
			}
		}

		// One slot at a_p0. a_marked = equipped highlight, a_cast = this slot's spell is charging / channeling, a_set = a
		// gear set's items (the first one is a_form).
		void DrawSlot(const SlotStyle& st, ImVec2 p0, RE::TESForm* a_form, Hand a_hand, bool a_marked, const Actions::CastInfo* a_cast,
			const std::string& a_key, const std::vector<RE::TESForm*>* a_set = nullptr)
		{
			const bool gearSet = a_set && a_set->size() > 1;
			const auto   list = st.list;
			const auto&  colors = *st.colors;
			const float  size = st.size;
			const float  alpha = st.alpha;
			const ImVec2 p1{ p0.x + size, p0.y + size };
			const bool   nordic = st.shape == SlotShape::kSquare;
			const auto   g = Geometry(st, p0);

			if (nordic) {
				DrawIcon(list, st.barEmpty, p0, p1, st.background);
			} else {
				ImDrawListManager::AddConvexPolyFilled(list, g.outline.data(), static_cast<int>(g.outline.size()), st.background);
			}

			if (a_form) {
				const bool available = Actions::IsAvailable(a_form);
				const bool affordable = Actions::CanAfford(a_form, a_hand);
				const auto tint = !available ? st.unavailable : !affordable ? st.noMagicka : st.white;
				if (gearSet) {
					DrawGearSet(st, g, *a_set);
				} else if (const auto icon = Icons::ForForm(a_form); nordic) {
					DrawIcon(list, icon, g.iconMin, g.iconMax, tint);
				} else {
					DrawIconPoly(list, icon, g.icon, g.iconMin, g.iconMax, tint);
				}

				if (a_marked) {
					DrawHighlight(st, p0, g, st.equipped, 0.06f);
				}

				// cooldown: shrinking towards the bottom, or sweeping around like a clock
				const auto [remaining, total] = Actions::Cooldown(a_form);
				if (remaining > 0.0f && total > 0.0f) {
					const float frac = std::clamp(remaining / total, 0.0f, 1.0f);
					if (st.cooldownStyle == CooldownStyle::kClock) {
						FillSweep(list, g.icon, g.center, frac, st.cooldown);
					} else if (const auto part = ClipBelow(g.icon, g.iconMax.y - (g.iconMax.y - g.iconMin.y) * frac); part.size() >= 3) {
						ImDrawListManager::AddConvexPolyFilled(list, part.data(), static_cast<int>(part.size()), st.cooldown);
					}
					// Seconds down to the last tenth (rounded up: "0.0" would look ready while it isn't). Not for the short
					// wait after every cast (release animation): its sweep is plain to see, numbers on all slots would flicker.
					if (st.showCooldownText && total >= kCooldownTextMinTotal) {
						const float tenths = std::ceil(remaining * 10.0f) / 10.0f;
						const auto  text = tenths < 10.0f ? std::format("{:.1f}", tenths) : std::format("{:.0f}", std::ceil(remaining));
						const auto ts = TextSize(st.labelSize, text);
						DrawText(list, st.labelSize, ImVec2{ p0.x + (size - ts.x) * 0.5f, p0.y + (size - ts.y) * 0.5f }, text, colors.text, alpha);
					}
				}

				// the cooldown just ended: a short glow over the picture and along the frame
				if (const float glow = st.readyGlow ? ReadyGlow(a_form) : 0.0f; glow > 0.0f) {
					ImDrawListManager::AddConvexPolyFilled(list, g.icon.data(), static_cast<int>(g.icon.size()), Color(colors.ready, alpha * glow * 0.3f));
					DrawHighlight(st, p0, g, Color(colors.ready, alpha * glow), 0.08f);
				}

				// charge / channel progress
				if (a_cast) {
					if (a_cast->channeling) {
						DrawHighlight(st, p0, g, st.channel, 0.09f);
					} else {
						const float barH = std::max(3.0f, size * 0.08f);
						ImDrawListManager::AddRectFilled(list, ImVec2{ p0.x, p1.y + 2 }, ImVec2{ p1.x, p1.y + 2 + barH }, st.chargeBack, 0.0f, 0);
						ImDrawListManager::AddRectFilled(list, ImVec2{ p0.x, p1.y + 2 }, ImVec2{ p0.x + size * a_cast->progress, p1.y + 2 + barH },
							st.charge, 0.0f, 0);
					}
				}

				// hand marker
				if (a_hand != Hand::kAuto && Bindings::UsesHand(a_form)) {
					const char* hand = a_hand == Hand::kLeft ? "L" : a_hand == Hand::kRight ? "R" : "D";
					DrawText(list, st.smallSize, ImVec2{ p0.x + size * 0.08f, p0.y + size * 0.04f }, hand, colors.handMarker, alpha);
				}

				// item count
				if (st.showItemCount && !gearSet) {
					if (const auto items = Actions::ItemCount(a_form); items >= 0) {
						DrawText(list, st.smallSize, ImVec2{ p0.x + size * 0.08f, p1.y - st.smallSize - size * 0.04f }, std::to_string(items), colors.text, alpha);
					}
				}
			}

			if (nordic) {
				DrawIcon(list, st.barOverlay, p0, p1, st.frame);
			} else {
				// a dark rim under the frame line keeps it readable on bright scenery
				const float width = BorderWidth(st);
				Outline(list, g.outline, Color(0, 0, 0, alpha * 0.6f), width + 2.0f);
				Outline(list, g.outline, st.frame, width);
			}

			if (!a_key.empty()) {
				// a long label (key combo "LT+Up") gets smaller to stay inside the slot
				auto        fontSize = st.labelSize;
				auto        ts = TextSize(fontSize, a_key);
				const float room = size * 0.86f;
				if (ts.x > room) {
					fontSize = std::max(7.0f, fontSize * room / ts.x);
					ts = TextSize(fontSize, a_key);
				}
				DrawText(list, fontSize, ImVec2{ p1.x - ts.x - size * 0.07f, p1.y - ts.y - size * 0.03f }, a_key, colors.keyLabel, alpha);
			}
		}
	}

	void __stdcall RenderHud()
	{
		std::scoped_lock lock(Config::Lock());

		Input::Update();
		UpdatePageNames();
		Config::SaveIfDirty();
		ItemIcons::Update();
		MagicMenuIcons::Update();

		const auto ctx = GetContext();
		if (!ctx) {
			return;
		}

		// animate towards the wanted state; while binding or in the settings the bar is just there
		const auto now = std::chrono::steady_clock::now();
		const float dt = lastFrame == std::chrono::steady_clock::time_point{} ?
		                     0.0f :
		                     std::min(std::chrono::duration<float>(now - lastFrame).count(), 0.1f);
		lastFrame = now;
		Bindings::UpdateFavorites(dt);  // here, not in the player update: the menus pause the game
		const auto& settings = Config::Get();
		WatchCooldowns(settings, now);
		const auto  page = Input::CurrentPage();
		const bool  oblivion = settings.keyMode == KeyMode::kOblivion;
		// Oblivion style: the main bar only shows up for a moment after a slot key (picking or binding), always in the
		// settings preview; extra bar keys don't bring it up. With the main bar key it only shows while opened (and
		// while binding).
		const auto picked = ctx->bindMenu || ctx->preview ? std::nullopt : Input::PickedSlot();
		const bool wantMain = picked || ((!oblivion || !settings.readyHideMainBar || Input::SinceSlotKey() < kPeekTime) &&
		                                    (ctx->bindMenu || Input::MainBarOpen()));
		if (ctx->preview) {
			mainShown = 1.0f;
		} else {
			const bool mainAppearing = wantMain && mainShown < 1.0f;
			mainShown = Approach(mainShown, wantMain ? 1.0f : 0.0f, dt / (mainAppearing ? kFadeInTime : kFadeOutTime));
		}
		if (ctx->preview || ctx->bindMenu) {
			shown = 1.0f;
			opacity = ctx->alpha;
		} else {
			if (shown <= 0.0f) {
				opacity = ctx->alpha;  // fully hidden: only the show animation fades it in
			}
			const bool appearing = ctx->visible && shown < 1.0f;
			shown = Approach(shown, ctx->visible ? 1.0f : 0.0f, dt / (appearing ? kFadeInTime : kFadeOutTime));
			opacity = Approach(opacity, ctx->alpha, dt / kOpacityTime);
		}
		const float eased = SmoothStep(shown);
		const float alpha = opacity * eased;
		if (alpha <= 0.01f) {
			return;
		}
		const float mainEased = SmoothStep(std::min(shown, mainShown));
		const float mainAlpha = opacity * mainEased;

		const auto& colors = settings.colors;
		const auto  io = GetIO();
		const auto  screen = io->DisplaySize;
		const float scale = screen.y / 1080.0f;
		const float size = settings.iconSize * scale;
		const float spacing = settings.spacing * scale;

		const int count = settings.slotCount;
		const int cols = std::clamp(settings.columns, 1, count);
		const int rows = (count + cols - 1) / cols;
		const float width = cols * size + (cols - 1) * spacing;
		const float height = rows * size + (rows - 1) * spacing;

		// while showing / hiding the bars sit a bit towards the screen edge they're anchored to (bottom bar: lower)
		const float slide = (1.0f - eased) * kSlideDistance * scale;
		// in the inventory / magic / favorites menu the bars can have a place of their own (menus cover the usual one)
		const bool  menuPlace = settings.menuPosition && (ctx->preview ? PreviewMenuPosition() : ctx->bindMenu);
		const float mainSlide = (1.0f - mainEased) * kSlideDistance * scale;
		const auto  barOrigin = [&](float a_slide) {
			return menuPlace ? Origin(settings.menuAnchor, settings.menuOffsetX, settings.menuOffsetY, { width, height }, screen, scale, 0.0f) :
			                   Origin(settings.anchor, settings.offsetX, settings.offsetY, { width, height }, screen, scale, a_slide);
		};
		const auto origin = barOrigin(mainSlide);

		const auto castInfo = Actions::CurrentCast();
		const auto selection = ctx->bindMenu ? Input::MenuSelection() : nullptr;
		const auto style = MakeStyle(settings, size, alpha);
		const auto mainStyle = MakeStyle(settings, size, mainAlpha);
		const auto readySpell = Bindings::GetForm(Page::kMain, kReadySpellSlot);
		const auto readyPotion = Bindings::GetForm(Page::kMain, kReadyPotionSlot);

		// one page's slots; only the bar in front (the one the slot keys use) shows key labels
		const auto drawBar = [&](Page a_page, ImVec2 a_origin, const SlotStyle& a_style, float a_spacing, bool a_front) {
			const float barSize = a_style.size;
			const float shrink = barSize / size;  // single slots moved in Bar Layout keep their place on a smaller bar
			for (int slot = 0; slot < count; ++slot) {
				const auto form = Bindings::GetForm(a_page, slot);
				if (!form && !settings.showEmptySlots && !ctx->bindMenu && !ctx->preview) {
					continue;
				}
				const auto&  offset = settings.slotOffsets[slot];
				const ImVec2 p0{ a_origin.x + (slot % cols) * (barSize + a_spacing) + offset[0] * scale * shrink,
					a_origin.y + (slot / cols) * (barSize + a_spacing) + offset[1] * scale * shrink };
				// equipped (spell in hand, current power, worn item, whole gear set) or picked for the Oblivion style cast /
				// potion key
				const auto& binding = Bindings::Get(a_page, slot);
				const auto  set = binding.IsGearSet() ? Bindings::ItemForms(binding) : std::vector<RE::TESForm*>{};
				const bool  worn = form && (binding.IsGearSet() ? Actions::IsWorn(binding) : Actions::IsEquipped(form));
				const bool  marked = worn || (form && oblivion && (form == readySpell || form == readyPotion));
				const bool  casting = castInfo && castInfo->page == a_page && castInfo->slot == slot;
				DrawSlot(a_style, p0, form, binding.hand, marked, casting ? &*castInfo : nullptr,
					a_front && settings.showKeyLabels ? Hotkeys::SlotLabel(settings, slot, true) : std::string{}, &set);
				if (a_front && ctx->preview && slot == PreviewSlot()) {
					DrawHighlight(a_style, p0, Geometry(a_style, p0), Color(255, 210, 100, 1.0f), 0.08f);
				}
				if (a_front && picked == slot) {
					DrawHighlight(a_style, p0, Geometry(a_style, p0), Color(colors.picked, a_style.alpha), 0.1f);
				}
			}
		};
		if (mainAlpha > 0.01f) {
			drawBar(page, origin, mainStyle, spacing, true);
		}

		// Always shown extra bars: smaller bars stacked above / below the bar in front. Holding / pressing an extra bar's
		// key brings it to the front and the main bar takes the small place.
		float stackTop = origin.y;
		float stackBottom = origin.y + height;
		const auto alwaysShown = [&](int a_bar) { return settings.modifierEnabled[a_bar] && settings.extraBarAlwaysShown[a_bar]; };
		if (std::ranges::any_of(std::views::iota(0, kModifierCount), alwaysShown)) {
			// the pages shown small: every always shown extra bar and the main bar, except the one in front. The main bar
			// keeps hiding where it hides in front (Oblivion style, main bar key).
			struct SmallBar
			{
				Page  page;
				int   bar;  // extra bar index, -1 for the main bar
				float alpha;
			};
			std::vector<SmallBar> smallBars;
			const auto mainPage = Bindings::MainPage();  // a weapon bar in the main bar's place
			for (int i = 0; i < kPageCount; ++i) {
				const bool main = i == 0;
				const auto other = main ? mainPage : static_cast<Page>(i);
				const int  bar = i - static_cast<int>(Page::kModifier1);
				if (other == page || (!main && !alwaysShown(bar))) {
					continue;
				}
				if (const float barAlpha = main ? mainAlpha : alpha; barAlpha > 0.01f) {
					smallBars.push_back({ other, main ? -1 : bar, barAlpha });
				}
			}

			const float smallSize = size * settings.extraBarScale;
			const float smallSpacing = spacing * settings.extraBarScale;
			const float smallWidth = cols * smallSize + (cols - 1) * smallSpacing;
			const float smallHeight = rows * smallSize + (rows - 1) * smallSpacing;
			const float gap = std::max(spacing, 6.0f * scale) + size * 0.1f;  // the charge bar under a slot fits in between
			const float labelSize = std::max(9.0f, smallSize * 0.3f);
			// next to the bar in front (stacked away from it), or at their own place (stacked downwards)
			const bool own = settings.extraBarPlace == ExtraBarPlace::kOwnPosition;
			const bool below = settings.extraBarPlace == ExtraBarPlace::kBelow;
			const auto smallCount = static_cast<float>(smallBars.size());
			const auto ownOrigin = Origin(settings.extraBarAnchor, settings.extraBarOffsetX, settings.extraBarOffsetY,
				{ smallWidth, smallCount * smallHeight + std::max(0.0f, smallCount - 1.0f) * gap }, screen, scale, slide);
			const auto stackOrigin = barOrigin(slide);
			float      ownY = ownOrigin.y;
			const float stackX = stackOrigin.x + (width - smallWidth) * 0.5f;
			for (const auto& [other, bar, barAlpha] : smallBars) {
				ImVec2 o;
				if (own) {
					o = { ownOrigin.x, ownY };
					ownY += smallHeight + gap;
				} else if (below) {
					o = { stackX, stackBottom + gap };
					stackBottom = o.y + smallHeight;
				} else {
					o = { stackX, stackTop - gap - smallHeight };
					stackTop = o.y;
				}
				const auto smallStyle = MakeStyle(settings, smallSize, barAlpha);
				drawBar(other, o, smallStyle, smallSpacing, false);
				// which bar it is: its key on the left
				if (settings.showPageName && bar >= 0) {
					const auto label = Hotkeys::ExtraBarLabel(settings, bar);
					const auto ts = TextSize(labelSize, label);
					const ImVec2 at{ std::max(0.0f, o.x - ts.x - smallSpacing - 4.0f), o.y + (smallSize - ts.y) * 0.5f };
					DrawText(smallStyle.list, labelSize, at, label, colors.text, barAlpha);
				}
			}
		}

		// Oblivion style ready slots: the picked spell, the picked potion and the current power, labelled with the
		// keys that use them
		const int  n = settings.readyShowPower ? 3 : 2;
		const auto extent = settings.readyVertical ? ImVec2{ size, n * size + (n - 1) * spacing } : ImVec2{ n * size + (n - 1) * spacing, size };
		const auto readyOrigin = menuPlace ?
		                             Origin(settings.menuReadyAnchor, settings.menuReadyOffsetX, settings.menuReadyOffsetY, extent, screen, scale, 0.0f) :
		                             Origin(settings.readyAnchor, settings.readyOffsetX, settings.readyOffsetY, extent, screen, scale, slide);
		if (oblivion) {
			const auto step = settings.readyVertical ? ImVec2{ 0.0f, size + spacing } : ImVec2{ size + spacing, 0.0f };
			for (int i = 0; i < n; ++i) {
				const ImVec2 p0{ readyOrigin.x + i * step.x, readyOrigin.y + i * step.y };
				if (i == 2) {
					const auto power = RE::PlayerCharacter::GetSingleton()->GetActorRuntimeData().selectedPower;
					DrawSlot(style, p0, power, Hand::kAuto, false, nullptr, ShortKeyName(ShoutKey()));
					continue;
				}
				const int  slot = i == 0 ? kReadySpellSlot : kReadyPotionSlot;
				const bool casting = castInfo && castInfo->slot == slot;
				DrawSlot(style, p0, i == 0 ? readySpell : readyPotion, Bindings::Get(Page::kMain, slot).hand, false, casting ? &*castInfo : nullptr,
					Hotkeys::Label(settings, i == 0 ? settings.castKey : settings.potionKey));
			}
		}

		// header line above the bar: page name / binding help
		std::string header;
		if (ctx->bindMenu) {
			header = selection ? Lang::F("Press a slot key to bind {}", selection->GetName()) : Lang::T("Select a spell or item, then press a slot key");
			if (IsExtraBar(page)) {
				const int bar = static_cast<int>(page) - static_cast<int>(Page::kModifier1);
				header += "  " + (Input::PageSwitched() ? std::format("[{}]", Lang::F("Extra bar {}", bar + 1)) :
				                                          Lang::F("[holding {}]", Hotkeys::Label(settings, settings.modifierKeys[bar])));
			} else if (const auto weaponBar = Bindings::WeaponBarIndex(page); weaponBar >= 0) {
				header += std::format("  [{}]", WeaponBarName(Bindings::WeaponBars()[weaponBar]));
			}
		} else if (settings.showPageName && IsExtraBar(page)) {
			header = Hotkeys::ExtraBarLabel(settings, static_cast<int>(page) - static_cast<int>(Page::kModifier1));
		} else if (const auto weaponBar = settings.showPageName ? Bindings::WeaponBarIndex(page) : -1; weaponBar >= 0) {
			header = WeaponBarName(Bindings::WeaponBars()[weaponBar]);  // which weapon's bar the keys use
		}
		// above the main bar, or while binding with the main bar hidden (Oblivion style) above the small bar
		const bool aboveMain = mainAlpha > 0.01f;
		if (!header.empty() && (aboveMain || (oblivion && ctx->bindMenu))) {
			// above everything stacked over the main bar
			const auto  boxOrigin = aboveMain ? ImVec2{ origin.x, std::min(origin.y, stackTop) } : readyOrigin;
			const auto  box = aboveMain ? ImVec2{ width, std::max(origin.y + height, stackBottom) - boxOrigin.y } : extent;
			const float hs = std::max(12.0f, size * 0.32f);
			const auto  ts = TextSize(hs, header);
			float       y = boxOrigin.y - ts.y - spacing - 2.0f;
			if (y < 0.0f) {
				y = boxOrigin.y + box.y + spacing + 4.0f;
			}
			const float x = std::clamp(boxOrigin.x + (box.x - ts.x) * 0.5f, 0.0f, std::max(0.0f, screen.x - ts.x));
			const float headerAlpha = aboveMain ? std::max(mainAlpha, 0.8f * mainEased) : alpha;
			DrawText(style.list, hs, ImVec2{ x, y }, header, colors.text, headerAlpha);
		}
	}
}
