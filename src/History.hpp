// Undo/redo for changes made from a Squeegee module's menu or panel.
//
// Rack keeps one history (Edit > Undo, Cmd/Ctrl+Z). Knobs and buttons record
// themselves; anything a plugin changes on its own (a menu item, a drag, typed
// text) is only undoable if the plugin pushes a history::Action for it.
//
// Squeegee records every change the way Rack's own "Initialize" does: a
// history::ModuleChange holding the module's whole JSON before and after. Undo
// loads the old JSON back through dataFromJson(), so it restores every setting
// at once and needs no per-setting code. A change that resizes a panel also
// records the modules it pushed aside (history::ModuleMove), so undo puts them
// back where they were.
#pragma once

#include <rack.hpp>

namespace squeegee {


/** One undo step, opened before a change and committed after it. */
struct UndoStep {
	int64_t moduleId = -1;
	std::string name;
	json_t* oldJ = nullptr;
	bool movesModules = false;

	/** Snapshots `m`. Pass `movesModules` when the change can resize the panel. */
	UndoStep(engine::Module* m, const std::string& name, bool movesModules = false)
		: moduleId(m->id), name(name), movesModules(movesModules) {
		oldJ = APP->engine->moduleToJson(m);
		if (movesModules)
			APP->scene->rack->updateModuleOldPositions();
	}

	~UndoStep() {
		if (oldJ)
			json_decref(oldJ);
	}

	UndoStep(const UndoStep&) = delete;
	UndoStep& operator=(const UndoStep&) = delete;

	/** Builds the step without pushing it; NULL when nothing changed. */
	history::Action* take() {
		engine::Module* m = APP->engine->getModule(moduleId);
		if (!m || !oldJ)
			return nullptr;

		json_t* newJ = APP->engine->moduleToJson(m);
		history::ComplexAction* moves = movesModules ? APP->scene->rack->getModuleDragAction() : nullptr;
		bool changed = !json_equal(oldJ, newJ);
		bool moved = moves && !moves->isEmpty();
		if (!changed && !moved) {
			json_decref(newJ);
			delete moves;
			return nullptr;
		}

		history::ModuleChange* h = new history::ModuleChange;
		h->name = name;
		h->moduleId = moduleId;
		h->oldModuleJ = oldJ;
		h->newModuleJ = newJ;
		oldJ = nullptr;   // now owned by the action

		if (!moved) {
			delete moves;
			return h;
		}

		// Undo replays a ComplexAction backwards: the pushed modules return first,
		// then the panel gets its old width back.
		history::ComplexAction* c = new history::ComplexAction;
		c->name = name;
		c->push(h);
		for (history::Action* a : moves->actions)
			c->push(a);
		moves->actions.clear();
		delete moves;
		return c;
	}

	/** Pushes the step onto Rack's history, if anything changed. */
	void commit() {
		if (history::Action* a = take())
			APP->history->push(a);
	}
};


/** A menu label as an undo step name: Rack shows "Undo make other …". */
inline std::string undoName(std::string label) {
	if (!label.empty())
		label[0] = (char) std::tolower((unsigned char) label[0]);
	return label;
}


/** Every module in the rack, other than `self`, made from one of `models`. */
inline std::vector<engine::Module*> otherModules(engine::Module* self, const std::vector<plugin::Model*>& models) {
	std::vector<engine::Module*> out;
	if (!APP->scene || !APP->scene->rack)
		return out;
	for (app::ModuleWidget* mw : APP->scene->rack->getModules()) {
		if (!mw->module || mw->module == self)
			continue;
		if (std::find(models.begin(), models.end(), mw->model) != models.end())
			out.push_back(mw->module);
	}
	return out;
}


/** Copies the saved settings named `keys` (for example "bgHex") from `self` to
every other module made from one of `models`, as one undo step. Going through
the saved settings lets Typo and Blank share a background although they are
different modules: both store it under the same key. `adjust`, when given, may
then edit each target's settings before they are loaded (for example to clear a
setting that cannot be on together with a copied one). */
inline void copySettingsToOthers(engine::Module* self, const std::vector<plugin::Model*>& models,
		const std::vector<const char*>& keys, const std::string& name,
		std::function<void(json_t* data)> adjust = nullptr) {
	json_t* selfJ = APP->engine->moduleToJson(self);
	json_t* selfData = json_object_get(selfJ, "data");
	history::ComplexAction* all = new history::ComplexAction;
	all->name = name;

	for (engine::Module* other : otherModules(self, models)) {
		json_t* otherJ = APP->engine->moduleToJson(other);
		json_t* otherData = json_object_get(otherJ, "data");
		if (selfData && otherData) {
			UndoStep step(other, name);
			for (const char* key : keys) {
				json_t* v = json_object_get(selfData, key);
				if (v)
					json_object_set(otherData, key, v);
			}
			if (adjust)
				adjust(otherData);
			APP->engine->moduleFromJson(other, otherJ);
			if (history::Action* a = step.take())
				all->push(a);
		}
		json_decref(otherJ);
	}
	json_decref(selfJ);

	if (all->isEmpty())
		delete all;
	else
		APP->history->push(all);
}


/** Runs `change` on `m` as one undo step called `name`. */
template <typename F>
void undoable(engine::Module* m, const std::string& name, F change, bool movesModules = false) {
	UndoStep step(m, name, movesModules);
	change();
	step.commit();
}


} // namespace squeegee
