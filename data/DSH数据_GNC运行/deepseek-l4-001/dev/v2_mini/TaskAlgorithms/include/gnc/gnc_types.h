#ifndef GNC_TYPES_H
#define GNC_TYPES_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    GNC_STATUS_OK = 0,
    GNC_STATUS_BAD_ARGUMENT = -1,
    GNC_STATUS_NOT_IMPLEMENTED = 1
};

#ifdef __cplusplus
}
#endif

#endif /* GNC_TYPES_H */
