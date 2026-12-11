#include "build_id.h"

#include "ashdesk_build.h"

namespace ashdesk {

// 只有这个文件引用生成的头文件：换了提交只重编它
const char *buildId() { return ASHDESK_BUILD_ID; }

}  // namespace ashdesk
