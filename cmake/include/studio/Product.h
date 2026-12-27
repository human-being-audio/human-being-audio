// The product's identity, which hba_product (cmake/StudioProduct.cmake) compiles from studio.json and
// presets/programs.txt. It declares and never defines, so a unit that reads it compiles the same in every product and
// ccache hands one object to them all: a value written here would compile each of those units once per product.
#pragma once

#include <span>
#include <string_view>

namespace hba::product {

extern const char* const publisher;
extern const char* const name;
extern const char* const version;
extern const char* const slug;
extern const char* const source;
extern const char* const manual;
// What changed in each version: the site's changelog, opened in the browser at this version, so the page can say
// whether a newer one is out. Plug-ins check for nothing themselves.
extern const char* const changelog;
extern const char* const license;
// The factory presets' names as the host's program list, in presets/programs.txt's order (hba/host/host_programs.h).
extern const std::span<const std::string_view> programs;
// The newest "version" (or numeric "format") a factory preset carries; 0 when they carry none.
extern const int presetVersion;

} // namespace hba::product
