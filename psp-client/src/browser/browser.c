#include "browser.h"

#include <ctype.h>
#include <string.h>

static void copy_string(char *destination, size_t capacity, const char *source)
{
    size_t length = 0;

    if (capacity == 0) {
        return;
    }
    if (source != NULL) {
        while (source[length] != '\0' && length + 1 < capacity) {
            destination[length] = source[length];
            length++;
        }
    }
    destination[length] = '\0';
}

static int equal_case(const char *left, const char *right)
{
    while (*left != '\0' && *right != '\0') {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return 0;
        }
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

void browser_document_reset(struct BrowserDocument *document)
{
    if (document != NULL) {
        memset(document, 0, sizeof(*document));
    }
}

static int starts_case(const char *text, const char *prefix)
{
    while (*prefix != '\0') {
        if (*text == '\0' || tolower((unsigned char)*text) !=
                                  tolower((unsigned char)*prefix)) {
            return 0;
        }
        text++;
        prefix++;
    }
    return 1;
}

static int url_scheme(const char *url, size_t *scheme_length)
{
    size_t index = 0;

    if (!starts_case(url, "http://") && !starts_case(url, "https://")) {
        return 0;
    }
    while (url[index] != ':' && url[index] != '\0') {
        index++;
    }
    if (url[index] != ':' || url[index + 1] != '/' || url[index + 2] != '/') {
        return 0;
    }
    *scheme_length = index;
    return 1;
}

static int append_char(char *out, size_t cap, size_t *length, char value)
{
    if (*length + 1 >= cap) {
        return 0;
    }
    out[(*length)++] = value;
    out[*length] = '\0';
    return 1;
}

static int normalize_path(const char *input, size_t input_length, char *output,
                          size_t capacity)
{
    size_t starts[512];
    size_t count = 0;
    size_t index = 0;
    size_t written = 0;
    int trailing = input_length > 0 && input[input_length - 1] == '/';

    if (capacity == 0 || input_length >= 512) {
        return 0;
    }
    while (index < input_length) {
        size_t begin;
        while (index < input_length && input[index] == '/') {
            index++;
        }
        begin = index;
        while (index < input_length && input[index] != '/') {
            index++;
        }
        if (index == begin) {
            continue;
        }
        if (index - begin == 1 && input[begin] == '.') {
            if (index == input_length) trailing = 1;
        } else if (index - begin == 2 && input[begin] == '.' &&
                   input[begin + 1] == '.') {
            if (count > 0) {
                count--;
            }
            if (index == input_length) trailing = 1;
        } else {
            if (count >= sizeof(starts) / sizeof(starts[0])) {
                return 0;
            }
            starts[count++] = begin;
        }
    }
    output[written++] = '/';
    for (index = 0; index < count; index++) {
        size_t begin = starts[index];
        size_t end = begin;
        while (end < input_length && input[end] != '/') {
            end++;
        }
        if (written > 1 && !append_char(output, capacity, &written, '/')) {
            return 0;
        }
        while (begin < end) {
            if (!append_char(output, capacity, &written, input[begin++])) {
                return 0;
            }
        }
    }
    if (trailing && written > 1 && output[written - 1] != '/' &&
        !append_char(output, capacity, &written, '/')) {
        return 0;
    }
    output[written] = '\0';
    return 1;
}

int browser_resolve_url(const char *base_url, const char *reference, char *out,
                        size_t cap)
{
    char origin[512];
    char path[512];
    char normalized[512];
    const char *authority;
    const char *path_start;
    const char *suffix;
    const char *ref_path;
    size_t scheme_length;
    size_t authority_length;
    size_t base_path_length;
    size_t ref_length;
    size_t path_length;
    size_t out_length = 0;
    size_t index;

    if (out == NULL || cap == 0 || base_url == NULL || reference == NULL ||
        reference[0] == '\0' || (reference[0] == '/' && reference[1] == '/')) {
        return 0;
    }
    out[0] = '\0';
    while (isspace((unsigned char)*reference)) {
        reference++;
    }
    ref_length = strlen(reference);
    while (ref_length > 0 && isspace((unsigned char)reference[ref_length - 1])) {
        ref_length--;
    }
    if (ref_length == 0) {
        return 0;
    }
    for (index = 0; index < ref_length; index++) {
        unsigned char ch = (unsigned char)reference[index];
        if (ch <= 0x20 || ch == 0x7f || ch == '\\') {
            return 0;
        }
    }
    if (reference[0] == '#') {
        return 0;
    }
    if (reference[0] != '/' && reference[0] != '.' &&
        (isalpha((unsigned char)reference[0]) || reference[0] == '+')) {
        const char *colon = memchr(reference, ':', ref_length);
        const char *slash = memchr(reference, '/', ref_length);
        const char *question = memchr(reference, '?', ref_length);
        if (colon != NULL && (slash == NULL || colon < slash) &&
            (question == NULL || colon < question)) {
            char absolute[1024];
            size_t length;
            if (ref_length >= sizeof(absolute)) {
                return 0;
            }
            memcpy(absolute, reference, ref_length);
            absolute[ref_length] = '\0';
            if (!url_scheme(absolute, &scheme_length)) {
                return 0;
            }
            if (scheme_length == 5 && starts_case(absolute, "https://")) {
                absolute[4] = ' ';
                memmove(absolute + 4, absolute + 5, strlen(absolute + 5) + 1);
            }
            length = strlen(absolute);
            if (length >= cap) {
                return 0;
            }
            memcpy(out, absolute, length + 1);
            return 1;
        }
    }
    if (!url_scheme(base_url, &scheme_length)) {
        return 0;
    }
    authority = base_url + scheme_length + 3;
    path_start = authority;
    while (*path_start != '\0' && *path_start != '/' && *path_start != '?' &&
           *path_start != '#') {
        path_start++;
    }
    authority_length = (size_t)(path_start - authority);
    if (authority_length == 0 || authority_length >= sizeof(origin)) {
        return 0;
    }
    memcpy(origin, base_url, (size_t)(authority - base_url));
    memcpy(origin + (authority - base_url), authority, authority_length);
    origin[(size_t)(authority - base_url) + authority_length] = '\0';
    if (starts_case(origin, "https://")) {
        origin[4] = ' ';
        memmove(origin + 4, origin + 5, strlen(origin + 5) + 1);
    }
    suffix = reference + ref_length;
    (void)suffix;
    ref_path = reference;
    path_length = 0;
    if (reference[0] == '?') {
        path_start = authority + authority_length;
        base_path_length = 0;
        while (path_start[base_path_length] != '\0' &&
               path_start[base_path_length] != '?' &&
               path_start[base_path_length] != '#') {
            base_path_length++;
        }
        if (base_path_length == 0) {
            path[0] = '/';
            path_length = 1;
        } else {
            if (base_path_length >= sizeof(path)) {
                return 0;
            }
            memcpy(path, path_start, base_path_length);
            path_length = base_path_length;
        }
    } else {
        if (reference[0] == '/') {
            while (path_length < ref_length && reference[path_length] != '?' &&
                   reference[path_length] != '#') {
                path_length++;
            }
            ref_path = reference;
        } else {
            const char *base_path = authority + authority_length;
            size_t base_length = 0;
            while (base_path[base_length] != '\0' && base_path[base_length] != '?' &&
                   base_path[base_length] != '#') {
                base_length++;
            }
            while (ref_path[path_length] != '\0' && ref_path[path_length] != '?' &&
                   ref_path[path_length] != '#') {
                path_length++;
            }
            if (base_length == 0 || base_path[base_length - 1] == '/') {
                base_path_length = base_length;
            } else {
                base_path_length = base_length;
                while (base_path_length > 0 && base_path[base_path_length - 1] != '/') {
                    base_path_length--;
                }
            }
            if (base_path_length + path_length >= sizeof(path)) {
                return 0;
            }
            memcpy(path, base_path, base_path_length);
            memcpy(path + base_path_length, ref_path, path_length);
            path_length += base_path_length;
            ref_path = path;
        }
    }
    if (path_length == 0) {
        path[0] = '/';
        path_length = 1;
    }
    if (!normalize_path(ref_path, path_length, normalized, sizeof(normalized))) {
        return 0;
    }
    for (index = 0; origin[index] != '\0'; index++) {
        if (!append_char(out, cap, &out_length, origin[index])) {
            return 0;
        }
    }
    for (index = 0; normalized[index] != '\0'; index++) {
        if (!append_char(out, cap, &out_length, normalized[index])) {
            return 0;
        }
    }
    if (reference[0] == '?') {
        size_t query_length = ref_length;
        for (index = 0; index < query_length; index++) {
            if (!append_char(out, cap, &out_length, reference[index])) {
                return 0;
            }
        }
    } else {
        const char *tail = reference;
        while (*tail != '\0' && *tail != '?' && *tail != '#') {
            tail++;
        }
        while (*tail != '\0') {
            if (*tail == '#') {
                break;
            }
            if (!append_char(out, cap, &out_length, *tail++)) {
                return 0;
            }
        }
    }
    return 1;
}

static int decode_entity(const char *text, size_t length, unsigned int *value)
{
    if (length == 3 && memcmp(text, "amp", 3) == 0) *value = '&';
    else if (length == 2 && memcmp(text, "lt", 2) == 0) *value = '<';
    else if (length == 2 && memcmp(text, "gt", 2) == 0) *value = '>';
    else if (length == 4 && memcmp(text, "quot", 4) == 0) *value = '"';
    else if (length == 4 && memcmp(text, "apos", 4) == 0) *value = '\'';
    else if (length == 4 && memcmp(text, "nbsp", 4) == 0) *value = ' ';
    else if (length > 1 && text[0] == '#') {
        size_t index = 1;
        unsigned int base = 10;
        unsigned int result = 0;
        if (index < length && (text[index] == 'x' || text[index] == 'X')) {
            base = 16;
            index++;
        }
        if (index == length) return 0;
        for (; index < length; index++) {
            unsigned int digit;
            unsigned char ch = (unsigned char)text[index];
            if (ch >= '0' && ch <= '9') digit = ch - '0';
            else if (base == 16 && ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10;
            else if (base == 16 && ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10;
            else return 0;
            if (digit >= base || result > 0x10ffffU / base) return 0;
            result = result * base + digit;
        }
        *value = result;
    } else return 0;
    return 1;
}

static size_t utf8_encode(unsigned int value, char out[4])
{
    if (value > 0x10ffffU || (value >= 0xd800U && value <= 0xdfffU)) value = '?';
    if (value < 0x80U) { out[0] = (char)value; return 1; }
    if (value < 0x800U) {
        out[0] = (char)(0xc0U | (value >> 6)); out[1] = (char)(0x80U | (value & 63U)); return 2;
    }
    if (value < 0x10000U) {
        out[0] = (char)(0xe0U | (value >> 12)); out[1] = (char)(0x80U | ((value >> 6) & 63U)); out[2] = (char)(0x80U | (value & 63U)); return 3;
    }
    out[0] = (char)(0xf0U | (value >> 18)); out[1] = (char)(0x80U | ((value >> 12) & 63U)); out[2] = (char)(0x80U | ((value >> 6) & 63U)); out[3] = (char)(0x80U | (value & 63U)); return 4;
}

static void decode_text(const char *input, size_t length, char *output, size_t cap)
{
    size_t i = 0;
    size_t used = 0;
    if (cap == 0) return;
    output[0] = '\0';
    while (i < length && used + 1 < cap) {
        if (input[i] == '&') {
            size_t end = i + 1;
            unsigned int value;
            while (end < length && end - i <= 12 && input[end] != ';' &&
                   !isspace((unsigned char)input[end]) && input[end] != '<') end++;
            if (end < length && input[end] == ';' && decode_entity(input + i + 1, end - i - 1, &value)) {
                char encoded[4];
                size_t count = utf8_encode(value, encoded);
                if (used + count >= cap) break;
                memcpy(output + used, encoded, count); used += count; i = end + 1; continue;
            }
        }
        output[used++] = input[i++];
    }
    output[used] = '\0';
}

static const char *skip_space(const char *p)
{
    while (*p != '\0' && isspace((unsigned char)*p)) p++;
    return p;
}

static size_t read_name(const char **cursor, char *out, size_t cap)
{
    size_t length = 0;
    const char *p = *cursor;
    while (*p != '\0' && (isalnum((unsigned char)*p) || *p == '-' || *p == '_' || *p == ':')) {
        if (length + 1 < cap) out[length++] = *p;
        p++;
    }
    if (cap > 0) out[length] = '\0';
    *cursor = p;
    return length;
}

static int attribute_value(const char *tag, const char *wanted, char *out, size_t cap)
{
    const char *p = tag;
    char name[32];
    out[0] = '\0';
    while (*p != '\0' && *p != '>') {
        p = skip_space(p);
        if (*p == '/' || *p == '>') break;
        if (read_name(&p, name, sizeof(name)) == 0) { p++; continue; }
        p = skip_space(p);
        if (*p != '=') {
            if (equal_case(name, wanted)) {
                copy_string(out, cap, "1");
                return 1;
            }
            continue;
        }
        p = skip_space(p + 1);
        if (*p == '\'' || *p == '"') {
            char quote = *p++;
            const char *begin = p;
            while (*p != '\0' && *p != quote) p++;
            if (equal_case(name, wanted)) {
                decode_text(begin, (size_t)(p - begin), out, cap);
                return 1;
            }
            if (*p == quote) p++;
        } else {
            const char *begin = p;
            while (*p != '\0' && !isspace((unsigned char)*p) && *p != '>') p++;
            if (equal_case(name, wanted)) {
                decode_text(begin, (size_t)(p - begin), out, cap);
                return 1;
            }
        }
    }
    return 0;
}

static void add_line(struct BrowserDocument *document, const char *text)
{
    size_t length;
    if (document->line_count >= BROWSER_MAX_LINES || text == NULL || text[0] == '\0') return;
    length = strlen(text);
    if (length >= BROWSER_LINE_BYTES) length = BROWSER_LINE_BYTES - 1;
    memcpy(document->lines[document->line_count], text, length);
    document->lines[document->line_count][length] = '\0';
    document->line_count++;
}

static void append_label(char *label, size_t capacity, const char *text)
{
    size_t used = strlen(label);
    size_t index = 0;
    while (text[index] != '\0' && used + 1 < capacity) {
        char ch = text[index++];
        if (isspace((unsigned char)ch)) ch = ' ';
        if (ch == ' ' && (used == 0 || label[used - 1] == ' ')) continue;
        label[used++] = ch;
    }
    label[used] = '\0';
}

static int is_boundary_tag(const char *name)
{
    return equal_case(name, "br") || equal_case(name, "p") || equal_case(name, "li") ||
           (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && name[2] == '\0');
}

int browser_parse_html(const char *html, const char *base_url,
                       struct BrowserDocument *document)
{
    const char *p;
    int skip_depth = 0;
    char skipped[16] = "";
    int in_title = 0;
    int current_item = -1;
    int current_form = -1;
    char pending[256] = "";
    int pending_space = 0;

    if (document == NULL || html == NULL || base_url == NULL) return 0;
    browser_document_reset(document);
    p = html;
    while (*p != '\0') {
        if (*p != '<') {
            const char *begin = p;
            char decoded[256];
            char tag_name[32];
            while (*p != '\0' && *p != '<') p++;
            if (skip_depth != 0) continue;
            decode_text(begin, (size_t)(p - begin), decoded, sizeof(decoded));
            if (in_title) {
                append_label(document->title, sizeof(document->title), decoded);
            } else if (current_item >= 0 && document->items[current_item].kind == BROWSER_ITEM_LINK) {
                append_label(document->items[current_item].label, sizeof(document->items[current_item].label), decoded);
            } else if (current_item >= 0 && document->items[current_item].kind == BROWSER_ITEM_TEXT) {
                append_label(document->items[current_item].value, sizeof(document->items[current_item].value), decoded);
            } else if (current_item >= 0 && document->items[current_item].kind == BROWSER_ITEM_SUBMIT) {
                append_label(document->items[current_item].label, sizeof(document->items[current_item].label), decoded);
            } else {
                size_t i;
                for (i = 0; decoded[i] != '\0'; i++) {
                    if (isspace((unsigned char)decoded[i])) { pending_space = pending[0] != '\0'; continue; }
                    if (pending_space && pending[0] != '\0') append_label(pending, sizeof(pending), " ");
                    pending_space = 0;
                    {
                        char one[2] = {decoded[i], '\0'};
                        append_label(pending, sizeof(pending), one);
                    }
                }
            }
            (void)tag_name;
            continue;
        }
        {
            char tag[512];
            char name[32];
            const char *start = ++p;
            const char *end;
            int closing = 0;
            int self_close;
            size_t tag_len;
            while (*p != '\0' && *p != '>') p++;
            end = p;
            if (*p == '>') p++;
            tag_len = (size_t)(end - start);
            if (tag_len >= sizeof(tag)) tag_len = sizeof(tag) - 1;
            memcpy(tag, start, tag_len); tag[tag_len] = '\0';
            {
                const char *q = tag;
                q = skip_space(q);
                if (*q == '/') { closing = 1; q++; }
                q = skip_space(q);
                read_name(&q, name, sizeof(name));
            }
            self_close = tag_len > 0 && tag[tag_len - 1] == '/';
            if (skip_depth != 0) {
                if (!closing && equal_case(name, skipped)) skip_depth++;
                else if (closing && equal_case(name, skipped)) skip_depth--;
                continue;
            }
            if (!closing && (equal_case(name, "script") || equal_case(name, "style") ||
                             equal_case(name, "iframe") || equal_case(name, "canvas") ||
                             equal_case(name, "svg"))) {
                copy_string(skipped, sizeof(skipped), name);
                skip_depth = self_close ? 0 : 1;
                continue;
            }
            if (equal_case(name, "title")) {
                in_title = !closing;
                continue;
            }
            if (equal_case(name, "form")) {
                if (closing) current_form = -1;
                else if (document->form_count < BROWSER_MAX_FORMS) {
                    struct BrowserForm *form = &document->forms[document->form_count];
                    char action[512];
                    char method[32];
                    attribute_value(tag, "action", action, sizeof(action));
                    if (action[0] == '\0') copy_string(action, sizeof(action), base_url);
                    if (!browser_resolve_url(base_url, action, form->action, sizeof(form->action))) form->action[0] = '\0';
                    attribute_value(tag, "method", method, sizeof(method));
                    form->method_post = equal_case(method, "post");
                    current_form = document->form_count++;
                }
                continue;
            }
            if (equal_case(name, "a")) {
                if (closing) {
                    current_item = -1;
                    if (pending[0] != '\0') { add_line(document, pending); pending[0] = '\0'; pending_space = 0; }
                } else if (document->item_count < BROWSER_MAX_ITEMS) {
                    struct BrowserItem *item = &document->items[document->item_count];
                    char href[512];
                    memset(item, 0, sizeof(*item));
                    item->kind = BROWSER_ITEM_LINK;
                    item->form_index = -1;
                    attribute_value(tag, "href", href, sizeof(href));
                    if (browser_resolve_url(base_url, href, item->url, sizeof(item->url))) {
                        current_item = document->item_count++;
                    }
                }
                continue;
            }
            if (equal_case(name, "input")) {
                if (document->item_count < BROWSER_MAX_ITEMS && current_form >= 0) {
                    struct BrowserItem *item = &document->items[document->item_count];
                    char type[32], checked[16];
                    memset(item, 0, sizeof(*item));
                    attribute_value(tag, "type", type, sizeof(type));
                    attribute_value(tag, "name", item->name, sizeof(item->name));
                    attribute_value(tag, "value", item->value, sizeof(item->value));
                    item->checked = attribute_value(tag, "checked", checked, sizeof(checked));
                    item->form_index = current_form;
                    if (equal_case(type, "password")) item->kind = BROWSER_ITEM_PASSWORD;
                    else if (equal_case(type, "submit")) item->kind = BROWSER_ITEM_SUBMIT;
                    else if (equal_case(type, "checkbox")) item->kind = BROWSER_ITEM_CHECKBOX;
                    else if (equal_case(type, "hidden")) item->kind = BROWSER_ITEM_HIDDEN;
                    else item->kind = BROWSER_ITEM_TEXT;
                    if (item->kind == BROWSER_ITEM_CHECKBOX && item->value[0] == '\0')
                        copy_string(item->value, sizeof(item->value), "on");
                    if (item->kind == BROWSER_ITEM_SUBMIT)
                        copy_string(item->label, sizeof(item->label), item->value[0] ? item->value :
                                    (item->name[0] ? item->name : "submit"));
                    if (item->name[0] != '\0') document->item_count++;
                }
                continue;
            }
            if (equal_case(name, "button")) {
                if (closing) {
                    if (current_item >= 0 && document->items[current_item].kind == BROWSER_ITEM_SUBMIT) {
                        struct BrowserItem *item = &document->items[current_item];
                        if (!item->label[0])
                            copy_string(item->label, sizeof(item->label),
                                        item->name[0] ? item->name :
                                        (item->value[0] ? item->value : "submit"));
                        if (!item->value[0])
                            copy_string(item->value, sizeof(item->value), item->label[0] ? item->label : "submit");
                        if (item->label[0]) add_line(document, item->label);
                    }
                    current_item = -1;
                } else if (current_form >= 0 && document->item_count < BROWSER_MAX_ITEMS) {
                    struct BrowserItem *item = &document->items[document->item_count];
                    char type[32];
                    attribute_value(tag, "type", type, sizeof(type));
                    if (equal_case(type, "button") || equal_case(type, "reset"))
                        continue;
                    memset(item, 0, sizeof(*item));
                    item->kind = BROWSER_ITEM_SUBMIT;
                    item->form_index = current_form;
                    attribute_value(tag, "name", item->name, sizeof(item->name));
                    attribute_value(tag, "value", item->value, sizeof(item->value));
                    current_item = document->item_count++;
                }
                continue;
            }
            if (equal_case(name, "textarea")) {
                if (closing) current_item = -1;
                else if (document->item_count < BROWSER_MAX_ITEMS && current_form >= 0) {
                    struct BrowserItem *item = &document->items[document->item_count];
                    memset(item, 0, sizeof(*item)); item->kind = BROWSER_ITEM_TEXT; item->form_index = current_form;
                    attribute_value(tag, "name", item->name, sizeof(item->name));
                    if (item->name[0] != '\0') current_item = document->item_count++;
                }
                continue;
            }
            if (closing && is_boundary_tag(name)) {
                if (pending[0] != '\0') { add_line(document, pending); pending[0] = '\0'; pending_space = 0; }
            } else if (!closing && is_boundary_tag(name) && pending[0] != '\0') {
                add_line(document, pending); pending[0] = '\0'; pending_space = 0;
            }
        }
    }
    if (pending[0] != '\0') add_line(document, pending);
    if (current_item >= 0 && document->items[current_item].label[0] != '\0') {
        add_line(document, document->items[current_item].label);
    }
    return 1;
}

static int encode_component(const char *text, char *out, size_t cap, size_t *used)
{
    static const char hex[] = "0123456789ABCDEF";
    const unsigned char *p = (const unsigned char *)text;
    while (*p != '\0') {
        unsigned char ch = *p++;
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '*') {
            if (*used + 1 >= cap) return 0;
            out[(*used)++] = (char)ch;
        } else if (ch == ' ') {
            if (*used + 1 >= cap) return 0;
            out[(*used)++] = '+';
        } else {
            if (*used + 3 >= cap) return 0;
            out[(*used)++] = '%';
            out[(*used)++] = hex[ch >> 4];
            out[(*used)++] = hex[ch & 15];
        }
    }
    return 1;
}

int browser_build_form_body(const struct BrowserDocument *document,
                            int form_index, char *out, size_t cap,
                            int *has_password)
{
    size_t used = 0;
    int count = 0;
    int index;

    if (has_password != NULL) *has_password = 0;
    if (document == NULL || out == NULL || cap == 0 || form_index < 0 ||
        form_index >= document->form_count) return 0;
    out[0] = '\0';
    for (index = 0; index < document->item_count; index++) {
        const struct BrowserItem *item = &document->items[index];
        if (item->form_index != form_index || item->name[0] == '\0' ||
            (item->kind == BROWSER_ITEM_CHECKBOX && !item->checked) ||
            (item->kind == BROWSER_ITEM_SUBMIT && !item->checked)) continue;
        if (count > 0) {
            if (used + 1 >= cap) { out[0] = '\0'; return 0; }
            out[used++] = '&';
        }
        if (!encode_component(item->name, out, cap, &used) || used + 1 >= cap) {
            out[0] = '\0'; return 0;
        }
        out[used++] = '=';
        if (!encode_component(item->value, out, cap, &used)) {
            out[0] = '\0'; return 0;
        }
        if (item->kind == BROWSER_ITEM_PASSWORD && item->value[0] != '\0' && has_password != NULL) {
            *has_password = 1;
        }
        count++;
    }
    out[used] = '\0';
    return 1;
}
