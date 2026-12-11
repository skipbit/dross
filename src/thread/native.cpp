#include "thread/native.h"

namespace dross::native {

bool on_main_thread()
{
    static const thread_local bool kIsMain = is_main_thread();
    return kIsMain;
}

}  // namespace dross::native
