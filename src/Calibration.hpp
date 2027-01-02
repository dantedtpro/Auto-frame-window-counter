#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace afw::reach {
// One independent fit per input direction. Reserve the newest observations
// to reject a correction that no longer matches this part of the trajectory.
struct Residuals {
    std::array<float,192> values{};
    int n=0;
    void add(float value){
        if(n<int(values.size()) && std::isfinite(value))values[n++]=value;
    }
    float correction(float limit)const{
        if(n<9)return 0;
        auto a=values;
        int train=n-n/3;
        std::nth_element(a.begin(),a.begin()+train/2,a.begin()+train);
        float delta=std::clamp(a[train/2],-limit,limit);
        float old=0,adjusted=0;
        int better=0;
        for(int i=train;i<n;++i){
            float before=std::abs(a[i]), after=std::abs(a[i]-delta);
            old+=std::min(before,limit);adjusted+=std::min(after,limit);
            better+=after<before;
        }
        return better*3>=2*(n-train) && adjusted<.85f*old ? delta:0.f;
    }
};
struct Fit {
    // Local vertical motion in fixed point units, normalized for gravity.
    float delta[2]{};
};
}
