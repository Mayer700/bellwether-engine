#include "Bellwether/EditorUI.h"
#include "Bellwether/RuntimeHUD.h"
#include "Bellwether/VulkanContext.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <iostream>
#include <stdexcept>

using namespace Bellwether;

int main(int argumentCount, char** arguments)
{
	try
	{
		if (argumentCount != 2)
			throw std::invalid_argument("Expected an evidence output directory");
		auto directory = std::filesystem::absolute(arguments[1]);
		std::filesystem::create_directories(directory);
		Json report = {{"Checks", Json::object()}};
		auto check = [&](bool condition, const char* name)
		{
			report["Checks"][name] = condition;
			if (!condition)
				throw std::runtime_error(name);
		};
		VulkanContext context(1280, 800, "Bellwether UI verification", true);
		Scene empty;
		context.SetScene(empty, directory);
		glm::vec3 lastPreviewPosition{0};
		{
			EditorUI ui(
				context.GetWindow(), context.GetGraphicsDevice(), directory,
				[&](const Scene& scene, const std::filesystem::path& root)
				{
					if (scene.Exists(1))
						lastPreviewPosition = scene.GetEntity(1).Transform.Translation;
					context.SetScene(scene, root);
				},
				[&](const RenderSettings& settings) { context.SetRenderSettings(settings); });
			context.SetOverlayRenderer(
				[&](nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width, uint32_t height)
				{ ui.Render(commands, framebuffer, width, height); });
			auto frame = [&](const std::function<void(ImGuiIO&)>& inject = {})
			{
				ui.Frame(
					[&](ImGuiIO& io)
					{
						io.AddFocusEvent(true);
						io.DeltaTime = 1.f / 60;
						if (inject)
							inject(io);
					});
				context.RenderFrame();
			};
			frame();
			frame();
			auto viewport = ui.GetViewportBounds();
			auto* inspector = ImGui::FindWindowByName("Inspector");
			auto* hierarchy = ImGui::FindWindowByName("Hierarchy");
			auto* assets = ImGui::FindWindowByName("Asset Browser");
			check(inspector && hierarchy && assets && viewport[2] > viewport[0] && viewport[3] > viewport[1] &&
					  viewport[0] >= hierarchy->Pos.x + hierarchy->Size.x && viewport[2] <= inspector->Pos.x &&
					  viewport[3] <= assets->Pos.y,
				  "ViewportBoundsExcludeDockedPanels");
			auto click = [&](const char* name, float fraction = .5f)
			{
				auto bounds = ui.GetWidgetBounds(name);
				float x = bounds[0] + (bounds[2] - bounds[0]) * fraction, y = (bounds[1] + bounds[3]) * .5f;
				frame(
					[&](ImGuiIO& io)
					{
						io.AddMousePosEvent(x, y);
						io.AddMouseButtonEvent(0, true);
					});
				frame(
					[&](ImGuiIO& io)
					{
						io.AddMousePosEvent(x, y);
						io.AddMouseButtonEvent(0, false);
					});
			};
			auto shortcut = [&](ImGuiKey key)
			{
				frame(
					[&](ImGuiIO& io)
					{
						io.AddKeyEvent(ImGuiMod_Ctrl, true);
						io.AddKeyEvent(key, true);
					});
				frame(
					[&](ImGuiIO& io)
					{
						io.AddKeyEvent(key, false);
						io.AddKeyEvent(ImGuiMod_Ctrl, false);
					});
			};
			click("Create");
			check(ui.GetDocument().GetScene().GetEntities().size() == 1, "MouseCreatesEntity");
			check(ui.GetSelection() == 1 && ui.GetDocument().IsDirty(), "CreateSelectsAndMarksDirty");
			click("Name");
			shortcut(ImGuiKey_A);
			frame([](ImGuiIO& io) { io.AddInputCharactersUTF8("Winter Cabin"); });
			click("Apply");
			check(ui.GetDocument().GetScene().GetEntity(1).Name == "Winter Cabin", "KeyboardRenamesEntity");
			shortcut(ImGuiKey_Z);
			check(ui.GetDocument().GetScene().GetEntity(1).Name == "Entity", "KeyboardUndoUsesDocumentHistory");
			shortcut(ImGuiKey_Y);
			check(ui.GetDocument().GetScene().GetEntity(1).Name == "Winter Cabin", "KeyboardRedoRestoresEntity");
			ui.DuplicateSelection();
			check(ui.GetDocument().GetScene().GetEntities().size() == 2, "DuplicateCreatesOneEntity");
			ui.GetDocument().Undo();
			check(ui.GetDocument().GetScene().GetEntities().size() == 1, "SingleUndoRevertsEntireDuplicate");
			ui.Select(1);
			frame();
			click("Name");
			shortcut(ImGuiKey_A);
			frame([](ImGuiIO& io) { io.AddKeyEvent(ImGuiKey_Backspace, true); });
			frame([](ImGuiIO& io) { io.AddKeyEvent(ImGuiKey_Backspace, false); });
			click("Apply");
			frame();
			frame();
			check(!ui.GetError().empty(), "ValidationErrorPersistsAcrossIdleFrames");
			check(ui.GetDocument().GetScene().GetEntity(1).Name == "Winter Cabin", "InvalidInspectorEditRollsBack");
			ui.Select(1);
			frame();
			ui.Capture(directory / "Editor.ppm", 1280, 800);
			check(ui.GetVertexCount() > 1000 && ui.GetDrawCount() > 5, "EditorFontAndGeometryRendered");
			ImGui::SetWindowFocus("Scene & Lighting");
			frame();
			frame();
			auto beforeGrade = ui.GetDocument().GetScene().GetRenderSettings().Serialize();
			click("Exposure", .25f);
			frame();
			check(ui.GetDocument().GetScene().GetRenderSettings().Serialize() != beforeGrade,
				  "EditorGradeCommitsOnRelease");
			shortcut(ImGuiKey_Z);
			check(ui.GetDocument().GetScene().GetRenderSettings().Serialize() == beforeGrade,
				  "EditorGradeKeyboardUndoRestoresScene");
			click("Saturation", .65f);
			frame();
			check(ui.GetDocument().GetScene().GetRenderSettings().Exposure == beforeGrade["Exposure"].get<float>(),
				  "UndoSynchronizesGradingDraft");
			ui.Capture(directory / "EditorGrading.ppm", 1280, 800);
			Scene simulation = ui.GetDocument().GetScene();
			simulation.GetEntity(1).Script = "Preview.lua";
			simulation.Save(directory / "Preview.bwscene");
			AtomicWrite(directory / "Preview.lua", "function OnUpdate(dt) Engine.SetPosition(1, 2, 3, 4) end");
			ui.OpenScene(directory / "Preview.bwscene");
			auto beforeSimulation = ui.GetDocument().GetScene().Serialize();
			ui.StartSimulation();
			frame();
			frame();
			check(ui.IsSimulating() && lastPreviewPosition == glm::vec3(2, 3, 4),
				  "OwnedSceneScriptPreviewUpdatesWithoutFault");
			ui.StopSimulation();
			check(ui.GetDocument().GetScene().Serialize() == beforeSimulation, "ScriptPreviewPreservesAuthoringScene");
			ui.GetDocument().Apply(Json::array({{{"Operation", "Create"}, {"Name", "Unsaved"}}}));
			ui.RequestClose();
			frame();
			check(!ui.IsCloseApproved(), "DirtyCloseRequiresDecision");
			click("CancelDiscard");
			check(!ui.IsCloseApproved(), "CancelPreservesOpenDocument");
			context.SetOverlayRenderer({});
		}
		{
			RuntimeHUD hud(context.GetWindow(), context.GetGraphicsDevice());
			hud.SetColorStudioOpen(true);
			RenderSettings settings;
			RuntimeTelemetry telemetry;
			context.SetOverlayRenderer(
				[&](nvrhi::ICommandList* commands, nvrhi::IFramebuffer* framebuffer, uint32_t width, uint32_t height)
				{ hud.Render(commands, framebuffer, width, height); });
			auto frame = [&](const std::function<void(ImGuiIO&)>& inject = {})
			{
				hud.Frame(telemetry, settings,
						  [&](ImGuiIO& io)
						  {
							  io.AddFocusEvent(true);
							  io.DeltaTime = 1.f / 60;
							  if (inject)
								  inject(io);
						  });
				context.SetRenderSettings(settings);
				context.RenderFrame();
			};
			frame();
			frame();
			auto click = [&](const char* name, float fraction = .5f)
			{
				auto bounds = hud.GetWidgetBounds(name);
				float x = bounds[0] + (bounds[2] - bounds[0]) * fraction, y = (bounds[1] + bounds[3]) * .5f;
				frame(
					[&](ImGuiIO& io)
					{
						io.AddMousePosEvent(x, y);
						io.AddMouseButtonEvent(0, true);
					});
				frame(
					[&](ImGuiIO& io)
					{
						io.AddMousePosEvent(x, y);
						io.AddMouseButtonEvent(0, false);
					});
			};
			auto before = settings.Serialize();
			click("Saturation", .75f);
			frame();
			check(settings.Serialize() != before && settings.ColorGrading.Preset == 0,
				  "ColorSliderChangesLiveSettings");
			check(hud.WantsMouseInput(), "StudioCapturesMouse");
			hud.SetError("Geometry ray tracing is unavailable for this world; raster preview remains active.");
			frame();
			frame();
			auto errorBounds = hud.GetWidgetBounds("PreviewError");
			check(!hud.GetError().empty() && errorBounds[2] > errorBounds[0] && errorBounds[3] > errorBounds[1],
				  "RejectedSettingsMessagePersistsAndRenders");
			click("GradeUndo");
			check(settings.Serialize() == before, "RuntimeGradeUndoRestoresSettings");
			click("GradeRedo");
			check(settings.Serialize() != before, "RuntimeGradeRedoRestoresEdit");
			click("GradeCompare");
			check(settings.Serialize() == before, "GradeComparisonRestoresReference");
			click("DismissError");
			check(hud.GetError().empty(), "SettingsErrorDismissesWithoutLosingGradeHistory");
			hud.Capture(directory / "ColorStudio.ppm", 1280, 800);
			context.Resize(800, 600);
			frame();
			frame();
			auto* studio = ImGui::FindWindowByName("Color Grading Studio");
			check(studio && studio->Pos.x >= 0 && studio->Pos.y >= 0 && studio->Pos.x + studio->Size.x <= 800 &&
					  studio->Pos.y + studio->Size.y <= 600,
				  "StudioStaysFullyInsideResizedWindow");
			hud.Capture(directory / "ColorStudio800.ppm", 800, 600);
			check(ImGui::GetIO().DisplaySize.x == 800 && ImGui::GetIO().DisplaySize.y == 600,
				  "NativeResizeUpdatesUILayout");
			hud.SetVisible(false);
			frame();
			check(!hud.WantsMouseInput() && !hud.WantsKeyboardInput(), "HiddenHUDReleasesInput");
			check(ImGui::GetDrawData()->TotalVtxCount == 0, "HiddenHUDClearsDrawData");
			context.SetOverlayRenderer({});
		}
		context.Shutdown();
		check(context.GetValidationErrors() == 0, "CleanNVRHIShutdown");
		report["Device"] = context.GetDeviceName();
		report["Total"] = report["Checks"].size();
		AtomicWrite(directory / "UIVerification.json", report.dump(2));
		std::cout << "EDITOR_UI " << report["Total"] << " checks passed\n";
		return 0;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Native UI test failed: " << exception.what() << '\n';
		return 1;
	}
}
