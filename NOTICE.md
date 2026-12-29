# Source and license inventory

- MaaProtoInput derives from [Ilyaki/ProtoInput](https://github.com/Ilyaki/ProtoInput/tree/425b6fad7a1fed596673014c66875677c6412fff). The MIT text for Copyright (c) 2021 Ilyaki is in LICENSE.
- EasyHook is built into the Windows binaries. Its root license is MIT (Copyright (c) 2009 Christoph Husse and Copyright (c) 2012 Justin Stenning). Individual source notices also credit Justin Stenning in 2015. See lib/EasyHook/LICENSE or licenses/EasyHook.txt in the archives.
- The two lib/EasyHook/DriverShared/ASM/HookSpecific assembly sources carry separate LGPL-2.1-or-later notices, Copyright (C) 2009 Christoph Husse. See licenses/LGPL-2.1.txt. Keep the corresponding source and build materials for each binary version. Verify the licensing of these files and the distribution of statically linked binaries before public release.
- The embedded udis86 decoder credits Vivek Thampi, including 2002–2009 and 2013 notices. See lib/EasyHook/DriverShared/Disassembler/udis86-LICENSE.txt or licenses/udis86.txt in the archives.
- The five generated NETFX headers under lib/compat/netfx match lib/Blackbone/src/3rd_party in the ProtoInput revision linked above. They are build inputs only. Microsoft notices are preserved in the files. Their redistribution terms have not been verified.

The SDK and runtime archives omit the private build headers, test programs and development tools.
