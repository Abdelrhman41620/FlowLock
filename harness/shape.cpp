// Prints the shaped (presentation-form) Arabic for every line it reads, which
// is what the interface itself draws. Used to letter the review captions.
#include <iostream>
#include <string>
#include "ui/arabic.h"

int main() {
  std::string line;
  while (std::getline(std::cin, line)) std::cout << ShapeArabicUtf8(line) << "\n";
  return 0;
}
