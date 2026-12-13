#include "f12_event_lifecycle.hpp"
#include "f12_native_rx_owner.hpp"
#include <type_traits>
#include <cstdio>
template<class T> constexpr bool unique_owner = !std::is_copy_constructible<T>::value && !std::is_copy_assignable<T>::value && !std::is_move_constructible<T>::value && !std::is_move_assignable<T>::value;
static_assert(unique_owner<neptun::f12::events::Lifecycle>, "event owner cannot be copied");
static_assert(unique_owner<neptun::f12::rx_owner::Gate>, "gate cannot be copied");
static_assert(unique_owner<neptun::f12::rx_owner::NativeOwner>, "native owner cannot be copied");
int main(){std::printf("UNIQUE_OWNER_PASS 12 compile-time traits; sizes=%zu/%zu/%zu\n",sizeof(neptun::f12::events::Lifecycle),sizeof(neptun::f12::rx_owner::Gate),sizeof(neptun::f12::rx_owner::NativeOwner));}
