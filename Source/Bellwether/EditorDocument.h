#pragma once

#include "Scene.h"
#include <functional>
#include <vector>

namespace Bellwether
{

	// The UI owns no alternate scene schema. Every edit is validated by Scene.
	class EditorDocument
	{
	  public:
		using Preview = std::function<void(const Scene&, const std::filesystem::path&)>;
		explicit EditorDocument(const std::filesystem::path& assetRoot, Preview preview = {});
		const Scene& GetScene() const;
		const std::filesystem::path& GetPath() const;
		const std::filesystem::path& GetAssetRoot() const;
		bool IsDirty() const;
		bool CanUndo() const;
		bool CanRedo() const;
		void New();
		void Open(const std::filesystem::path& path);
		void Save(const std::filesystem::path& path);
		void Apply(const Json& commands);
		void Undo();
		void Redo();

	  private:
		void Commit(Scene candidate, std::vector<Scene>& source, std::vector<Scene>& destination);
		void ValidatePreview(const Scene& candidate, const std::filesystem::path& root) const;
		Scene m_Scene;
		Json m_Saved;
		bool m_Dirty = false;
		std::filesystem::path m_Path, m_AssetRoot;
		Preview m_Preview;
		std::vector<Scene> m_Undo, m_Redo;
		static constexpr size_t s_HistoryLimit = 64;
	};

} // namespace Bellwether
