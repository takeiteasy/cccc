# cccc Built Program Exception

Version 1.0

Programs that you build with cccc are yours to license as you like, although parts of cccc end up inside them. cccc itself stays under the GNU GPLv3.

This is an additional permission under section 7 of the GNU General Public License, version 3 ("GPLv3"). It applies to every file of cccc that is under the GPLv3, whether or not the file mentions it. Third-party components keep their own licenses, listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Definitions

- **cccc**: the C compiler, virtual machine, libraries and headers distributed with this file, and modified versions of them that carry this exception.
- **Build Tool**: cccc, or another program that includes cccc, is itself distributed under the GPLv3, and builds programs from source code that its user supplies.
- **Built Program**: a program or library that a Build Tool produces from such source code.
- **Runtime Parts**: the parts of cccc, in source or binary form, that a Build Tool places in a Built Program or beside it for the program to run. They may be all of cccc's core library.

## Permission

You may convey a Built Program that contains or is combined with Runtime Parts under terms of your choice, and the GPLv3 does not apply to the Built Program because of them, provided that:

1. if you changed the Runtime Parts, you offer the source code of the changed Runtime Parts under the GPLv3; and
2. the Built Program's main purpose is not to offer cccc's own functions: compiling or interpreting C, or serving as a library for that.

## What this does not cover

- Conveying cccc itself, changed or not.
- An application that links or loads cccc's library and is not a Built Program.

Both follow the GPLv3 alone.

## Your changes to cccc

If you modify cccc, you may extend this exception to your version, but you are not obliged to. If you do not, delete this file and the statements that refer to it from your version.
