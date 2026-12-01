#pragma once
#include <string>
// lang: 0 = English, 1 = Arabic. Returned strings are UTF-8, already shaped for Arabic.
const char* Tr(const char* key, int lang);
// Label with a stable ImGui ID: translated text + "###id".
std::string Lbl(const char* key, int lang, const char* id);
