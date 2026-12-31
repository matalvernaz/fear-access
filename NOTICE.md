# The licence of F.E.A.R. Access

F.E.A.R. Access, a mod that makes F.E.A.R. playable without sight: https://github.com/matalvernaz/fear-access

Copyright (C) 2026 Matthew Alvernaz and F.E.A.R. Access contributors

This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License along with this program. If not, see <https://www.gnu.org/licenses/>.

## Additional permission under GNU AGPL version 3 section 7

If you modify this program, or any covered work, by linking or combining it with F.E.A.R. (in any release or patch), with its expansions Extraction Point and Perseus Mandate, or with a program that loads plug-ins into them (or with a modified version of any of these), containing parts covered by the terms of their own licences, the licensors of this program grant you additional permission to convey the resulting work.

This permission is about this program only. It gives nobody any right to the game, its expansions or such a loader: those stay under their own terms.

## What these terms cover

They cover everything in this repository but the four recorded sounds, and every change that is taken into it. In the setup they cover the mod's own programs and texts, and the sounds that tools/make_sounds.py makes. What else the setup carries has its own terms:

- wall.wav, opening.wav, closing.wav and blocked.wav, the recorded sounds, are in the public domain (Creative Commons 0). sounds/CREDITS.md says whose they are.
- prism.dll is Prism, under the Mozilla Public License 2.0: https://github.com/ethindp/prism
- The mod's programs hold small parts of the runtime of the compiler that makes them: mingw-w64's, LLVM's and Zig's, each under its own free licence. The texts are in installer/licences.
- The tables in fear_access_levels are names and places read out of the game's own level files. The tool that reads them, tools/make_level_names.py, is under the terms above; what it read is the game's.
- The setup program itself is made with Inno Setup, which has its own licence: https://jrsoftware.org/isinfo.php
