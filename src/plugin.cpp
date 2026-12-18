#include "plugin.hpp"


Plugin* pluginInstance;


void init(Plugin* p) {
	pluginInstance = p;

	p->addModel(modelSqueegeeLabel);
	p->addModel(modelSqueegeeBlank);
	p->addModel(modelSqueegeeBackground);
	p->addModel(modelGamepad);
	p->addModel(modelGamepadGates);
	p->addModel(modelGamepadFeedback);
	p->addModel(modelGamepadGyro);
}
