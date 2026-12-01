#pragma once

#include "Scene.h"
#include <imgui.h>

namespace Bellwether
{

	inline void LoadUIFont(float size = 17.f)
	{
		auto path = GetExecutableDirectory() / "Fonts" / "Roboto-Medium.ttf";
		std::error_code error;
		if (std::filesystem::is_regular_file(path, error))
		{
			ImFontConfig font;
			font.OversampleH = font.OversampleV = 2;
			if (ImGui::GetIO().Fonts->AddFontFromFileTTF(path.string().c_str(), size, &font))
				return;
			throw std::runtime_error("Cannot load packaged UI font: " + path.string());
		}
		ImFontConfig font;
		font.SizePixels = 13.f;
		ImGui::GetIO().Fonts->AddFontDefault(&font);
	}

} // namespace Bellwether
