#include "plugin.hpp"


Plugin* pluginInstance;


void init(Plugin* p) {
	pluginInstance = p;

	p->addModel(modelSqueegeeLabel);
	p->addModel(modelSqueegeeBlank);
	p->addModel(modelSqueegeeBackground);
}
