/* The built-in config: config/default.conf, turned into a C array by the Makefile. */
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "default_conf.inc"   /* default_conf[], default_conf_len */

const char *config_default_text(void)
{
    static char *text;
    if (!text) {
        text = malloc(default_conf_len + 1);
        if (!text) return "";
        memcpy(text, default_conf, default_conf_len);
        text[default_conf_len] = 0;
    }
    return text;
}
