#pragma once
#include <winrt/base.h>

namespace dx {
// For a background thread only. Declare before the objects that use the apartment.
class WorkerApartment {
public:
    WorkerApartment(){winrt::init_apartment(winrt::apartment_type::multi_threaded);}
    ~WorkerApartment(){winrt::uninit_apartment();}
    WorkerApartment(const WorkerApartment&)=delete;
    WorkerApartment& operator=(const WorkerApartment&)=delete;
};
}
