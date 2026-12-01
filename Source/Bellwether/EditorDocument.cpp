#include "EditorDocument.h"

#include <algorithm>
#include <stdexcept>

namespace Bellwether
{

	EditorDocument::EditorDocument(const std::filesystem::path& assetRoot, Preview preview)
		: m_Saved(m_Scene.Serialize()), m_AssetRoot(std::filesystem::weakly_canonical(assetRoot)),
		  m_Preview(std::move(preview))
	{
	}

	const Scene& EditorDocument::GetScene() const
	{
		return m_Scene;
	}
	const std::filesystem::path& EditorDocument::GetPath() const
	{
		return m_Path;
	}
	const std::filesystem::path& EditorDocument::GetAssetRoot() const
	{
		return m_AssetRoot;
	}
	bool EditorDocument::IsDirty() const
	{
		return m_Dirty;
	}
	bool EditorDocument::CanUndo() const
	{
		return !m_Undo.empty();
	}
	bool EditorDocument::CanRedo() const
	{
		return !m_Redo.empty();
	}

	void EditorDocument::ValidatePreview(const Scene& candidate, const std::filesystem::path& root) const
	{
		if (m_Preview)
			m_Preview(candidate, root);
	}

	void EditorDocument::New()
	{
		Scene candidate;
		ValidatePreview(candidate, m_AssetRoot);
		m_Scene = std::move(candidate);
		m_Saved = m_Scene.Serialize();
		m_Dirty = false;
		m_Path.clear();
		m_Undo.clear();
		m_Redo.clear();
	}

	void EditorDocument::Open(const std::filesystem::path& path)
	{
		auto resolved = std::filesystem::weakly_canonical(path);
		Scene candidate;
		candidate.Load(resolved);
		ValidatePreview(candidate, resolved.parent_path());
		m_Scene = std::move(candidate);
		m_Path = std::move(resolved);
		m_AssetRoot = m_Path.parent_path();
		m_Saved = m_Scene.Serialize();
		m_Dirty = false;
		m_Undo.clear();
		m_Redo.clear();
	}

	void EditorDocument::Save(const std::filesystem::path& path)
	{
		auto resolved = std::filesystem::weakly_canonical(path);
		if (resolved.extension() != ".bwscene")
			throw std::invalid_argument("Scene filename must end with .bwscene");
		if (resolved.parent_path() != m_AssetRoot)
			for (auto id : m_Scene.GetEntities())
				if (!m_Scene.GetEntity(id).ModelAsset.empty() || !m_Scene.GetEntity(id).Script.empty())
					throw std::invalid_argument("Save scenes with models or scripts in their asset folder; moving "
												"assets is not implemented yet");
		m_Scene.Save(resolved);
		m_Path = std::move(resolved);
		m_AssetRoot = m_Path.parent_path();
		m_Saved = m_Scene.Serialize();
		m_Dirty = false;
	}

	void EditorDocument::Apply(const Json& commands)
	{
		Scene candidate = m_Scene;
		candidate.ApplyCommands(commands);
		if (candidate.Serialize() == m_Scene.Serialize())
			return;
		bool dirty = candidate.Serialize() != m_Saved;
		ValidatePreview(candidate, m_AssetRoot);
		if (m_Undo.size() == s_HistoryLimit)
			m_Undo.erase(m_Undo.begin());
		m_Undo.push_back(m_Scene);
		m_Redo.clear();
		m_Scene = std::move(candidate);
		m_Dirty = dirty;
	}

	void EditorDocument::Commit(Scene candidate, std::vector<Scene>& source, std::vector<Scene>& destination)
	{
		bool dirty = candidate.Serialize() != m_Saved;
		ValidatePreview(candidate, m_AssetRoot);
		if (destination.size() == s_HistoryLimit)
			destination.erase(destination.begin());
		destination.push_back(m_Scene);
		m_Scene = std::move(candidate);
		m_Dirty = dirty;
		source.pop_back();
	}

	void EditorDocument::Undo()
	{
		if (m_Undo.empty())
			throw std::logic_error("Nothing to undo");
		Commit(m_Undo.back(), m_Undo, m_Redo);
	}

	void EditorDocument::Redo()
	{
		if (m_Redo.empty())
			throw std::logic_error("Nothing to redo");
		Commit(m_Redo.back(), m_Redo, m_Undo);
	}

} // namespace Bellwether
