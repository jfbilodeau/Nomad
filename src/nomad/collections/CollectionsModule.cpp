// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/collections/RegisterKeyValueType.hpp>
#include <nomad/collections/RegisterListType.hpp>
#include <nomad/collections/RegisterMapType.hpp>

#include <nomad/system/Module.hpp>

NOMAD_MODULE_EXPORT void configureModule(nomad::ModuleContext* context, nomad::ModuleCallbacks*) noexcept(false) {
    if (context->mode == nomad::ModuleMode::Packaging) {
        return;
    }
    auto* runtime = &context->tools.getRuntime();
    nomad::registerKeyValueType(runtime);
    nomad::registerListType(runtime);
    nomad::registerMapType(runtime);
}
