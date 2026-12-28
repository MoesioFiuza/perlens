#pragma once

#include <string>
#include <string_view>

namespace perflens::platform::linuxos {

[[nodiscard]] std::string lookup_pci_device(std::string_view vendor_hex, std::string_view device_hex);

} // namespace perflens::platform::linuxos
