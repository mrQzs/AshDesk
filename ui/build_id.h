#pragma once

namespace ashdesk {

// 编出这个程序的提交（构建时 tools/ashdesk_build_id.cmake 生成的 ashdesk_build.h）；源码不在 git 里时是 "unknown"
const char *buildId();

}  // namespace ashdesk
