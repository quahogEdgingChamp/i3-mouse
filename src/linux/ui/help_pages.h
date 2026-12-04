/* The topics of the Help window and the page of each. The text of a page is
 * written once, in help_pages.c, help_keys.c and help_guides.c; keys, paths
 * and settings in it follow the running config. The C twin of HelpPages.swift. */
#ifndef I3M_UI_HELP_PAGES_H
#define I3M_UI_HELP_PAGES_H

#include "help_parts.h"

#define HELP_TOPIC_COUNT 9

typedef struct {
    const char *id;          /* for help_window_select: "getting-started", ... */
    const char *icon;
    const char *title;
    const char *keywords;    /* words a search matches besides the text of the page */
    void      (*build)(GtkWidget *page);     /* adds the parts to a part_page_new column */
} help_topic;

extern const help_topic HELP_TOPICS[HELP_TOPIC_COUNT];

void help_build_all_keys(GtkWidget *page);                /* help_keys.c */
void help_build_customizing(GtkWidget *page);             /* help_guides.c */
void help_build_troubleshooting(GtkWidget *page);

#endif
