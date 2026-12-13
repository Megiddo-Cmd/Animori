#ifndef BROWSER_H
#define BROWSER_H

#include <stddef.h>

#define BROWSER_MAX_LINES 48
#define BROWSER_LINE_BYTES 112
#define BROWSER_MAX_ITEMS 24
#define BROWSER_MAX_FORMS 4
#define BROWSER_MAX_FIELDS 8

enum BrowserItemKind {
    BROWSER_ITEM_LINK = 0,
    BROWSER_ITEM_TEXT = 1,
    BROWSER_ITEM_PASSWORD = 2,
    BROWSER_ITEM_SUBMIT = 3,
    BROWSER_ITEM_CHECKBOX = 4,
    BROWSER_ITEM_HIDDEN = 5
};

struct BrowserItem {
    int kind;
    int form_index;
    int checked;
    char label[64];
    char name[64];
    char value[128];
    char url[512];
};

struct BrowserForm {
    char action[512];
    int method_post;
};

struct BrowserDocument {
    char title[128];
    char lines[BROWSER_MAX_LINES][BROWSER_LINE_BYTES];
    int line_count;
    struct BrowserItem items[BROWSER_MAX_ITEMS];
    int item_count;
    struct BrowserForm forms[BROWSER_MAX_FORMS];
    int form_count;
};

void browser_document_reset(struct BrowserDocument *document);
int browser_parse_html(const char *html, const char *base_url,
                       struct BrowserDocument *document);
int browser_resolve_url(const char *base_url, const char *reference, char *out,
                        size_t cap);
int browser_build_form_body(const struct BrowserDocument *document,
                            int form_index, char *out, size_t cap,
                            int *has_password);

#endif
