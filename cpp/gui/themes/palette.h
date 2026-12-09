// cpp/gui/themes/palette.h
// QPalette iz tokena teme. Paleta boji sve što stylesheet ne pokriva: redove listi,
// standardne dijaloge (QFileDialog, QMessageBox), polja za izbor i Fusion kontrole.
#pragma once

#include <QPalette>

#include "themes/theme.h"

namespace aw {

QPalette buildPalette(const Theme& theme);

}  // namespace aw
