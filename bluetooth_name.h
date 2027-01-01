#ifndef BLUETOOTH_NAME_H
#define BLUETOOTH_NAME_H

#define BLUETOOTH_NAME_MAX_BYTES 64
#define BLUETOOTH_NAME_DEFAULT "Mac Switch Speaker"

/* Names must be nonempty UTF-8 without control characters, at most 64 bytes.
 * The stored name outlives BTstack's pointer to it. Invalid input leaves it intact. */
int bluetooth_name_set(const char *name);
const char *bluetooth_name_get(void);
const char *bluetooth_name_json(void);
#endif
