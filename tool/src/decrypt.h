#pragma once
#include "util.h"
// Turn the encrypted EBOOT.BIN of the disc into the ELF inside it. An ELF is returned unchanged.
Bytes decryptEboot(const Bytes& eboot);
