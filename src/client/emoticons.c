/*
 * RetroTalk - emoticons.c
 * 90년대 텍스트 이모티콘을 유니코드 기호로 확장한다.
 */
#include "client.h"

#include <string.h>

typedef struct {
    const char *pattern;
    const char *replacement;
} emote_map_t;

static const emote_map_t emotes[] = {
    {":-)", "☺"}, {":)", "☺"}, {":-(", "☹"}, {":(", "☹"},
    {":D", "☺"},  {";)", "☺"},  {"<3", "♥"},  {":P", "☺"},
    {"8)", "☺"},  {":'(", "☹"}, {":O", "☺"},  {":/", "☹"},
    {"^^", "☺"},  {"ㅋㅋ", "☺"}, {"ㅎㅎ", "☺"}
};

char *rt_emoticon_expand(const char *text)
{
    if (!text) return g_strdup("");
    GString *out = g_string_new(NULL);
    const char *p = text;
    while (*p) {
        int matched = 0;
        for (size_t i = 0; i < sizeof(emotes) / sizeof(emotes[0]); ++i) {
            size_t n = strlen(emotes[i].pattern);
            if (strncmp(p, emotes[i].pattern, n) == 0) {
                g_string_append(out, emotes[i].replacement);
                p += n;
                matched = 1;
                break;
            }
        }
        if (!matched) {
            g_string_append_c(out, *p++);
        }
    }
    return g_string_free(out, FALSE);
}
