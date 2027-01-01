/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#include <stdio.h>

#include "regex/StringMatcher.h"
#include "system/SetupSystem.h"

using namespace muscle;

// Just some quick testing of the StringMatcher class simple-pattern-matching ability
int main(int argc, char ** argv)
{
   CompleteSetupSystem css;

   if (argc <= 1)
   {
      printf("Usage:  testregex 'pattern' 'str1' 'str2' [...]\n");
      return 5;
   }

   StringMatcher sm(argv[1], true);  // true==simplepattern
   printf("Testing pattern: \"%s\"%s\n", argv[1], sm.IsPatternUnique()?" (UNIQUE)":"");
   for (int i=2; i<argc; i++) printf("String [%s] %s the pattern.\n", argv[i], sm.Match(argv[i]) ? "matches" : "does not match");

   return(0);
}
