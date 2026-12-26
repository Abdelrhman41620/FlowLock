#pragma once
#include <string>
// lang: 0 = English, 1 = Arabic. Returned strings are UTF-8, already shaped for Arabic.
const char* Tr(const char* key, int lang);
// Label with a stable ImGui ID: translated text + "###id".
std::string Lbl(const char* key, int lang, const char* id);
// Every entry's English and Arabic text, handed to a visitor. The review harness
// uses it to prove that every character the interface can print exists in the
// font atlas before a screen is judged: a glyph the atlas does not carry comes
// out as a question mark in the real window and never in the harness.
void I18nVisit(void (*fn)(const char* text, void* ud), void* ud);
