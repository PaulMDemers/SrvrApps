#define FIND_APP
#ifdef _WIN32
#include "files_common.h"
#else
#include "linux/files_common.h"
#endif
const win_spec app_spec = {"Find Files", sizeof(state), init,      layout, draw,    action,
                           event,        tick,          open_path, NULL,   destroy, test};
