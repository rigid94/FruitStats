// sensors_ps5.h - the console side of sensors.h
#pragma once
#include "sensors.h"
void fs_ps5_ops(struct fs_ops *o);              // call once, before any thread: looks the functions up
void *fs_ps5_sym(const char *name);             // a libkernel function of this process, NULL: this firmware has none
