// Shared setup of the co-op menus: IW3SP-MOD's menu style (copied by tools/menus/gen_main_text.py) with wider buttons.
#include "ui/menudef.h"
#include "ui_mp/common_macro.inc"

#define CHOICE_X_START			0
#define CHOICE_Y_START			34
#define CHOICE_SEP_OFFSET_Y		-2
#define CHOICE_GROUP			"coop"

#include "ui_mp/menustyle.inc"
#include "ui/choices_setup_common.menu"

#undef CHOICE_SIZE_X
#undef CHOICE_SIZE_Y
#define CHOICE_SIZE_X			300
#define CHOICE_SIZE_Y			22
