#include "browser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  char url[512];
  char body[2048];
  int has_password = 0;
  struct BrowserDocument document;
  const char html[] =
      "<html><head><title>Proxy &amp; Browser</title><script>hidden()</script></head>"
      "<body><h1>Hello</h1><p>Simple page</p>"
      "<a href=\"https://example.org/next\">Next &amp; Page</a>"
      "<form action=\"/login\" method=\"post\">"
      "<input type=\"text\" name=\"user\" value=\"alice smith\">"
      "<input type=\"password\" name=\"pass\" value=\"s3cret\">"
      "<input type=\"checkbox\" name=\"remember\" value=\"yes\">"
      "<input type=\"checkbox\" name=\"accept\" value=\"1\" checked>"
      "<input type=\"hidden\" name=\"csrf\" value=\"token\">"
      "<input type=\"submit\" name=\"send\" value=\"Go\">"
      "<button name=\"continue\" value=\"yes\">Continue</button>"
      "</form></body></html>";

  assert(browser_resolve_url("http://example.org/a/b", "../next", url, sizeof(url)));
  assert(strcmp(url, "http://example.org/next") == 0);
  assert(browser_resolve_url("http://example.org/", "https://secure.example/path", url,
                             sizeof(url)));
  assert(strcmp(url, "http://secure.example/path") == 0);
  assert(!browser_resolve_url("http://example.org/", "javascript:alert(1)", url, sizeof(url)));

  assert(browser_parse_html(html, "http://example.org/start", &document));
  assert(strcmp(document.title, "Proxy & Browser") == 0);
  assert(document.form_count == 1);
  assert(document.item_count == 8);
  assert(document.items[0].kind == BROWSER_ITEM_LINK);
  assert(strcmp(document.items[0].label, "Next & Page") == 0);
  assert(strcmp(document.items[0].url, "http://example.org/next") == 0);
  assert(document.items[2].kind == BROWSER_ITEM_PASSWORD);
  assert(document.items[3].kind == BROWSER_ITEM_CHECKBOX && !document.items[3].checked);
  assert(document.items[4].kind == BROWSER_ITEM_CHECKBOX && document.items[4].checked);
  assert(document.items[7].kind == BROWSER_ITEM_SUBMIT);
  assert(strcmp(document.items[7].label, "Continue") == 0);
  document.items[7].checked = 1;
  assert(browser_build_form_body(&document, 0, body, sizeof(body), &has_password));
  assert(has_password);
  assert(strstr(body, "user=alice+smith") != NULL);
  assert(strstr(body, "pass=s3cret") != NULL);
  assert(strstr(body, "remember=") == NULL);
  assert(strstr(body, "accept=1") != NULL);
  assert(strstr(body, "csrf=token") != NULL);
  assert(strstr(body, "continue=yes") != NULL);
  assert(strstr(body, "send=Go") == NULL);

  puts("browser parser tests passed");
  return 0;
}
