#pragma once
#include "runtime/ConfigMigration.h"
#ifndef PRAXIS_CONFIG_STORAGE_TEST
#include "ll/api/reflection/Serialization.h"
#include "ll/api/reflection/Deserialization.h"
#endif

namespace praxis::companion {
// Startup and queued profile loads share raw validation, projection and v1
// migration. The caller retains the original document before normalization.
inline bool decodeRuntimeConfig(ConfigJson const& original,RuntimeConfig& result) {
    auto document=original;
    if(!normalizeFeatureKeybinds(document)||!document.contains("version"))return false;
    auto const sourceVersion=document["version"].get<unsigned>();
    if(sourceVersion!=1&&sourceVersion!=2)return false;
    RuntimeConfig candidate;
    auto defaults=ll::reflection::serialize<ConfigJson>(candidate).value();
    // The named-shape list is now dynamically sized. Old documents used a
    // fixed 32-entry array (and before that 8); keep every named entry, fill
    // fields added later from the current element template, cap only at the
    // safety bound and never reject a shorter list.
    auto normalizeShapeArray=[&](ConfigJson& document) {
        if(!document.is_object()||!document.contains("shapeOverlay")||!document["shapeOverlay"].is_object())return;
        auto& shape=document["shapeOverlay"];
        if(!shape.contains("shapes")||!shape["shapes"].is_array())return;
        auto const& templateShape=defaults["shapeOverlay"]["shapes"];
        if(!templateShape.is_array()||templateShape.empty())return;
        auto& entries=shape["shapes"];
        auto const& elementTemplate=templateShape[0];
        if(entries.empty())entries.push_back(elementTemplate);
        while(entries.size()>maxNamedShapes)entries.erase(entries.end()-1);
        if(elementTemplate.is_object())for(auto& entry:entries) {
            if(!entry.is_object()){entry=elementTemplate;continue;}
            for(auto const& [key,value]:elementTemplate.items())
                if(!entry.contains(key))entry[key]=value;
        }
    };
    normalizeShapeArray(document);
    // CommandKeys capacity/exact-modifier migration. The original schema had
    // 8 parallel slots and interpreted a stored modifier 0 as "Any". Version 2
    // stores the exact value (0 = no modifier, 8 = Any), so convert only old
    // documents (no layoutVersion marker) before the typed decoder runs. The
    // marker also keeps this conversion from ever touching a new profile.
    auto normalizeCommandKeys=[&](ConfigJson& document) {
        if(!document.is_object()||!document.contains("commandKeys"))return;
        auto& ck=document["commandKeys"];
        if(!ck.is_object())return;
        auto padArray=[&](char const* name,ConfigJson const& filler) {
            if(!ck.contains(name))ck[name]=ConfigJson::array();
            if(!ck[name].is_array())return;
            auto& values=ck[name];
            while(values.size()<commandKeysSlots)values.push_back(filler);
        };
        padArray("names",ConfigJson(""));
        padArray("keys",ConfigJson(0));
        padArray("modifiers",ConfigJson(0));
        padArray("modes",ConfigJson(0));
        padArray("delays",ConfigJson(0));
        padArray("repeats",ConfigJson(0));
        padArray("commands",ConfigJson(""));
        padArray("holds",ConfigJson(false));
        padArray("conflicts",ConfigJson(0));
        if(!ck.contains("layoutVersion")) {
            bool const parallel=ck["keys"].is_array()&&ck["names"].is_array()
                &&ck["commands"].is_array()&&ck["modifiers"].is_array();
            if(parallel)for(unsigned slot=0;slot<commandKeysSlots;++slot) {
                auto const key=ck["keys"][slot].is_number_integer()?ck["keys"][slot].get<int>():0;
                auto const name=ck["names"][slot].is_string()?ck["names"][slot].get<std::string>():std::string{};
                auto const command=ck["commands"][slot].is_string()?ck["commands"][slot].get<std::string>():std::string{};
                if(key>0&&!name.empty()&&!command.empty()&&ck["modifiers"][slot]==0)
                    ck["modifiers"][slot]=anyModifiers;
            }
            ck["layoutVersion"]=commandKeysSchemaVersion;
        }
    };
    normalizeCommandKeys(document);
    // The first Praxis LightOverlay used one `markerMode` enum for a combined
    // numbers/markers mode. The Java-parity schema separates numberMode from
    // markerMode; translate old profiles once so an old "markers only" profile
    // does not suddenly draw numbers or a cross instead of a square.
    if(document.contains("lightOptions")&&document["lightOptions"].is_object()) {
        auto& light=document["lightOptions"];
        if(!light.contains("numberMode")) {
            int const oldMarker=light.value("markerMode",0);
            int const oldLabel=light.value("labelMode",0);
            light["markerMode"]=oldMarker==0?0:1;
            if(oldMarker==2) {
                light["numberMode"]=0;
                light["numericDisplay"]=false;
            } else {
                light["numberMode"]=oldLabel==1?1:oldLabel==2?2:1;
            }
        }
    }
    auto typed=typedConfigDocument(document,defaults);
    if(!validConfigDocument(typed,defaults))return false;
    if(sourceVersion==1) {
        if(document.contains("zoomMultiplier")&&document["zoomMultiplier"].is_number())
            typed["zoomOptions"]["targetFov"]=document["zoomMultiplier"].get<float>()*70.f;
        if(document.contains("brightness")&&document["brightness"].is_number())
            typed["brightness"]=std::clamp(document["brightness"].get<float>(),1.f,25.f);
    }
    typed["version"]=2;
    ll::reflection::deserialize(candidate,typed).value();
    // Older documents had one global shape. Preserve it behind the explicit
    // legacy flag until the user converts it to a named shape entry.
    auto const shape = document.find("shapeOverlay");
    if(shape==document.end() || !shape->is_object() || !shape->contains("shapes"))
        candidate.shapeOverlay.legacySingleShape=candidate.shapeOverlay.enabled;
    if(!validRuntimeConfig(candidate))return false;
    result=std::move(candidate);return true;
}
}
