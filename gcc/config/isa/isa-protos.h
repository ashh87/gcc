/* Functions of isa.cc for isa.md and isa.h.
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

#ifndef GCC_ISA_PROTOS_H
#define GCC_ISA_PROTOS_H

/* How a function ends.  */
enum isa_end { ISA_RETURNS, ISA_RETURNS_TO_HANDLER, ISA_CALLS };

extern int isa_branch_cost (bool);
extern bool isa_symbolic_p (const_rtx);
extern bool isa_near_function_p (const_rtx);
extern bool isa_thread_offset_p (const_rtx);
extern void isa_expand_move (machine_mode, rtx, rtx);
extern void isa_expand_pair (rtx, rtx, rtx);
extern bool isa_two_p (rtx_insn *);
extern void isa_split_extend (rtx, rtx, bool);
extern bool isa_expand_choice (rtx *);
extern bool isa_expand_cstore (rtx *);
extern void isa_expand_number_cstore (rtx *);
extern void isa_expand_number_cbranch (rtx *);
extern bool isa_split_pair_p (rtx *);
extern void isa_split_pair (rtx *);
extern void isa_expand_cbranch (rtx *);
extern bool isa_loops_are_made;
extern void isa_split_loop_end (rtx *);
extern void isa_expand_compare_and_swap (rtx *);
extern bool isa_direct_branch_p (rtx_code);
extern bool isa_branch_p (rtx_code);
extern const char *isa_output_branch (rtx_insn *, rtx *);
extern bool isa_far_function_p (const_rtx);
extern const char *isa_access (rtx, const char *, const char *);
extern void isa_expand_masked (rtx *);
extern void isa_expand_mask (rtx, rtx_code, rtx, rtx);
extern void isa_expand_same (rtx, rtx);
extern void isa_expand_vector (rtx, rtx);
extern void isa_expand_whole (rtx_code, rtx, rtx, rtx);
extern const char *isa_call_text (const_rtx);
extern void isa_expand_call (rtx, rtx, rtx, bool);
extern void isa_expand_prologue (void);
extern void isa_expand_epilogue (isa_end);
extern int isa_saved_registers (void);
extern bool isa_epilogue_uses (int);
extern const char isa_name_macro[];
extern rtx isa_add (rtx, rtx, rtx);
extern rtx isa_thread_pointer (void);
extern void isa_expand_eh_return (rtx);
extern bool isa_can_use_return_p (void);
extern const char *isa_return_text (void);
extern bool isa_hard_regno_rename_ok (unsigned int, unsigned int);
extern HOST_WIDE_INT isa_initial_elimination_offset (int, int);
extern rtx isa_return_addr (int, rtx);

#endif
