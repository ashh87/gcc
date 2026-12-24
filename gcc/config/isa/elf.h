/* Where a bare machine has its headers.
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

/* As usual, but nothing of the tools' own directory when --sysroot names
   another: that directory is the sysroot by default (--with-sysroot), and what
   replaces it does so whole.  Include after the C++ library and GCC's own.  */
#define INCLUDE_DEFAULTS						\
  {									\
    { GPLUSPLUS_INCLUDE_DIR, "G++", 1, 1,				\
      GPLUSPLUS_INCLUDE_DIR_ADD_SYSROOT, 0 },				\
    { GPLUSPLUS_TOOL_INCLUDE_DIR, "G++", 1, 1,				\
      GPLUSPLUS_INCLUDE_DIR_ADD_SYSROOT, 1 },				\
    { GPLUSPLUS_BACKWARD_INCLUDE_DIR, "G++", 1, 1,			\
      GPLUSPLUS_INCLUDE_DIR_ADD_SYSROOT, 0 },				\
    { GCC_INCLUDE_DIR, "GCC", 0, 0, 0, 0 },				\
    { FIXED_INCLUDE_DIR, "GCC", 0, 0, 0, 0 },				\
    { NATIVE_SYSTEM_HEADER_DIR, 0, 0, 0, 1, 0 },			\
    { 0, 0, 0, 0, 0, 0 }						\
  }
