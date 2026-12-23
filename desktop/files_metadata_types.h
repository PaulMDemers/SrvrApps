#ifndef FILES_METADATA_TYPES_H
#define FILES_METADATA_TYPES_H
#include <stdint.h>
enum file_metadata_kind { FILE_KIND_REGULAR, FILE_KIND_FOLDER, FILE_KIND_LINK, FILE_KIND_OTHER };
struct file_metadata {
    uint64_t size;
    int64_t modified;
    enum file_metadata_kind kind;
    int modified_valid;
};
#endif
