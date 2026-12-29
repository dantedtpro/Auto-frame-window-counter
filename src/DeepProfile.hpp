#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace afw {
template<class Visit> void deepSettings(Visit visit) {
    visit("max-window",std::int64_t{16});
    visit("subframe",std::string("1/4"));
    visit("cbf-up-to",4.);
    visit("release-mode",std::string("Ship, wave, robot, swing"));
    visit("until-next",true);
    visit("margin-frames",std::int64_t{4});
    visit("survive-frames",std::int64_t{120});
    visit("flex-flight",true);
    visit("adapt-next",true);
    visit("rejoin",false);
}

// Only react to a profile transition. Loading the mod, starting a run,
// resuming a job or changing another option must never reset a manual edit.
struct ProfileSelection {
    bool deep;
    template<class Settings> void select(Settings* mod,std::string_view name) {
        if(deep==(name=="Deep")) return;
        deep=name=="Deep";
        deepSettings([&]<class T>(char const* key,T value) {
            auto saved=std::string("pre-deep-")+key;
            T current=mod->template getSettingValue<T>(key);
            if(deep) {
                mod->setSavedValue(saved,current);
                if(current!=value) mod->template setSettingValue<T>(key,value);
            } else if(current==value) {
                T previous=mod->template getSavedValue<T>(saved,current);
                if(previous!=current) mod->template setSettingValue<T>(key,previous);
            }
        });
    }
};

template<class Settings> bool customizedDeep(Settings* mod) {
    bool custom=false;
    deepSettings([&]<class T>(char const* key,T value) {
        if(mod->template getSettingValue<T>(key)!=value) custom=true;
    });
    return custom;
}
}
