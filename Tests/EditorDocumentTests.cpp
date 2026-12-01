#include "Bellwether/EditorDocument.h"
#include <iostream>
#include <stdexcept>

using namespace Bellwether;

int main(int argumentCount, char** arguments)
{
	try
	{
		if (argumentCount != 2)
			throw std::invalid_argument("Expected a writable test output directory");
		auto directory = std::filesystem::absolute(arguments[1]);
		std::filesystem::create_directories(directory);
		unsigned assertions = 0;
		auto check = [&](bool condition, const char* message)
		{
			if (!condition)
				throw std::runtime_error(message);
			assertions++;
		};
		bool rejectPreview = false;
		unsigned previews = 0;
		EditorDocument document(directory,
								[&](const Scene&, const std::filesystem::path&)
								{
									if (rejectPreview)
										throw std::runtime_error("Rejected renderer import");
									previews++;
								});
		check(!document.IsDirty() && !document.CanUndo(), "Fresh scene must be clean");
		document.Apply(Json::array({{{"Operation", "Create"}, {"Name", "Cabin"}}}));
		check(document.IsDirty() && document.CanUndo(), "Create must be undoable and dirty");
		document.Save(directory / "Scene.bwscene");
		check(!document.IsDirty(), "Save must mark the document clean");
		auto saved = document.GetScene().Serialize();
		Json grade = {{"Exposure", 1.6f},
					  {"ColorLift", Json::array({-.2f, .1f, 0.f})},
					  {"ColorGamma", Json::array({.8f, 1.f, 1.2f})},
					  {"ColorGain", Json::array({1.1f, .9f, 1.f})}};
		document.Apply(Json::array({{{"Operation", "SetRendererSettings"}, {"Settings", grade}}}));
		auto edited = document.GetScene().Serialize();
		check(document.IsDirty(), "Grade edit must mark the scene dirty");
		document.Undo();
		check(!document.IsDirty() && document.GetScene().Serialize() == saved,
			  "Undo must restore saved grade and dirty state");
		document.Redo();
		check(document.GetScene().Serialize() == edited, "Redo must restore full grade");
		rejectPreview = true;
		bool rejected = false;
		try
		{
			document.Undo();
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		check(rejected && document.GetScene().Serialize() == edited && document.CanUndo(),
			  "Failed preview must preserve scene and history");
		rejectPreview = false;
		rejected = false;
		try
		{
			document.Apply(Json::array({{{"Operation", "Rename"}, {"ID", 1}, {"Name", "Changed"}},
										{{"Operation", "SetModel"}, {"ID", 1}, {"Asset", "../Bad.glb"}}}));
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		check(rejected && document.GetScene().Serialize() == edited, "Invalid multi-command edit must roll back");
		document.Undo();
		document.Apply(Json::array({{{"Operation", "Rename"}, {"ID", 1}, {"Name", "Renamed"}}}));
		check(!document.CanRedo(), "New edits must discard the redo branch");
		document.Open(directory / "Scene.bwscene");
		check(document.GetScene().Serialize() == saved && !document.CanUndo(),
			  "Open must reset history and preserve stable IDs");
		rejected = false;
		try
		{
			document.Open(directory / "Missing.bwscene");
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		check(rejected && document.GetScene().Serialize() == saved && !document.IsDirty(),
			  "Failed open must preserve the document");
		document.Apply(Json::array({{{"Operation", "SetModel"}, {"ID", 1}, {"Asset", "Cabin.glb"}}}));
		std::filesystem::create_directories(directory / "Elsewhere");
		rejected = false;
		try
		{
			document.Save(directory / "Elsewhere" / "Moved.bwscene");
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		check(rejected && document.GetPath() == directory / "Scene.bwscene",
			  "Save As must not silently break relative assets");
		Scene scripted;
		scripted.CreateEntity("Scripted");
		scripted.GetEntity(1).Script = "Scene.lua";
		scripted.Save(directory / "Scripted.bwscene");
		document.Open(directory / "Scripted.bwscene");
		rejected = false;
		try
		{
			document.Save(directory / "Elsewhere" / "MovedScript.bwscene");
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		check(rejected && document.GetPath() == directory / "Scripted.bwscene",
			  "Save As must preserve relative scripts");
		document.New();
		check(document.GetScene().GetEntities().empty() && !document.IsDirty() && document.GetPath().empty(),
			  "New must clear scene state");
		check(previews >= 8, "Scene mutations must reach the shared renderer preview");
		std::cout << "EDITOR_DOCUMENT " << assertions << " checks passed\n";
		return 0;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Editor document test failed: " << exception.what() << '\n';
		return 1;
	}
}
