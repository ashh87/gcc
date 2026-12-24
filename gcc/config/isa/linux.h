/* Target `isa` with Linux.
   Copyright (C) 2026 The authors of the HLS project.

   This file is part of a modified GCC.

   GCC is free software; you can redistribute it and/or modify it
   under the terms of the GNU General Public License as published
   by the Free Software Foundation; either version 3, or (at your
   option) any later version.

   GCC is distributed in the hope that it will be useful, but WITHOUT
   ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
   or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
   License for more details.

   You should have received a copy of the GNU General Public License
   along with GCC; see the file COPYING3.  If not see
   <http://www.gnu.org/licenses/>.  */

/* What programs are to know of the architecture, by its usual names:
   ISA_LINUX_CPP_BUILTINS, and ISA_LINUX_MUSL and ISA_LINUX_GLIBC, the dynamic
   linkers of these C libraries.  */
#include "isa-linux.h"

#define TARGET_OS_CPP_BUILTINS()		\
  do						\
    {						\
      GNU_USER_TARGET_OS_CPP_BUILTINS ();	\
      ISA_LINUX_CPP_BUILTINS ();		\
    }						\
  while (0)

#undef MUSL_DYNAMIC_LINKER
#define MUSL_DYNAMIC_LINKER ISA_LINUX_MUSL
#define GLIBC_DYNAMIC_LINKER ISA_LINUX_GLIBC

#define CPP_SPEC "%{pthread:-D_REENTRANT}"

/* What programs use of shared objects they find in the global offset table, which
   only code for any address does: so they are such programs, unless they are
   static (--enable-default-pie).  */
#define LINK_SPEC "-m elf" ISA_LINUX_BITS "isa_linux %{shared} \
  %{!shared: \
    %{!static: \
      %{!static-pie: \
	%{rdynamic:-export-dynamic} \
	-dynamic-linker " GNU_USER_DYNAMIC_LINKER "}} \
    %{static:-static} \
    %{static-pie:-static -pie --no-dynamic-linker -z text}}"

#undef STARTFILE_SPEC
#define STARTFILE_SPEC GNU_USER_TARGET_STARTFILE_SPEC
#undef ENDFILE_SPEC
#define ENDFILE_SPEC GNU_USER_TARGET_ENDFILE_SPEC
