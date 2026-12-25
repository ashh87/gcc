/* Target `isa`: an instruction set from a description.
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

/* Everything here is the same for every instruction set.  What differs is in
   isa-set.h, isa-text.h and isa-insns.md, which hls-isa writes: --with-isa=<directory>
   says where they are.  A set has registers of 32 bits, or of 64
   (ISA_WIDE), and is little-endian.  */

#ifndef GCC_ISA_H
#define GCC_ISA_H

#include "isa-set.h"
/* Texts and names, only for the back end: so nothing else has to be compiled
   again for a set with the same numbers.  */
#ifdef IN_TARGET_CODE
#include "isa-text.h"
#endif

#define TARGET_CPU_CPP_BUILTINS()		\
  do						\
    {						\
      builtin_define ("__isa__");		\
      builtin_define (isa_name_macro);		\
      builtin_define_with_int_value		\
	("__isa_saved_registers__",		\
	 isa_saved_registers ());		\
      if (ISA_THREAD_POINTER >= 0)		\
	builtin_define_with_int_value		\
	  ("__isa_thread_pointer__", ISA_THREAD_POINTER); \
      if (isa_is_hard)				\
	builtin_define ("__isa_float_abi_hard__"); \
      if (isa_is_near)				\
	builtin_define ("__isa_cmodel_medany__"); \
      /* Of which floating-point numbers there are instructions, and how large \
	 the registers for them are, or 0 for those for integers.  */ \
      if (ISA_HAVE_HF)				\
	builtin_define ("__isa_float16__");	\
      if (ISA_HAVE_SF)				\
	builtin_define ("__isa_float32__");	\
      if (ISA_HAVE_DF)				\
	builtin_define ("__isa_float64__");	\
      if (ISA_HAVE_HF || ISA_HAVE_SF || ISA_HAVE_DF) \
	builtin_define_with_int_value		\
	  ("__isa_float_registers__", ISA_NUMBER_BYTES * 8); \
      builtin_assert ("cpu=isa");		\
      builtin_assert ("machine=isa");		\
    }						\
  while (0)

/* --with-float.  */
#define OPTION_DEFAULT_SPECS \
  {"float", "%{!mfloat-abi=*:-mfloat-abi=%(VALUE)}"}

#undef ASM_SPEC
#define ASM_SPEC "%{mfloat-abi=*:-mfloat-abi=%*} %{mno-relax}"

/* Of no C library in particular: `--specs' of one says more.  With
   --sysroot it is the one there, before that of the tools' directory.  */
#undef STARTFILE_SPEC
#define STARTFILE_SPEC \
  "%{-sysroot=*:%:if-exists-else(%R/lib/%M/crt0%O crt0%O%s); :crt0%O%s} \
   crtbegin%O%s"
#undef LINK_SPEC
#define LINK_SPEC "%{-sysroot=*:-L%*/lib/%M -L%*/lib}"
#undef ENDFILE_SPEC
#define ENDFILE_SPEC "crtend%O%s"

/* Storage.  */

#define BITS_BIG_ENDIAN 0
#define BYTES_BIG_ENDIAN 0
#define WORDS_BIG_ENDIAN 0
#define UNITS_PER_WORD (ISA_WIDE ? 8 : 4)
#define PARM_BOUNDARY BITS_PER_WORD
#define STACK_BOUNDARY ISA_STACK_ALIGN
#define PREFERRED_STACK_BOUNDARY ISA_STACK_ALIGN
#define FUNCTION_BOUNDARY (ISA_CODE_BYTES * 8)
#define BIGGEST_ALIGNMENT 128
#define EMPTY_FIELD_BOUNDARY 32
#define STRICT_ALIGNMENT 1
#define PCC_BITFIELD_TYPE_MATTERS 1

#define PROMOTE_MODE(MODE, UNSIGNEDP, TYPE)	\
  do						\
    {						\
      if (GET_MODE_CLASS (MODE) == MODE_INT	\
	  && GET_MODE_SIZE (MODE) < UNITS_PER_WORD) \
	{					\
	  /* An int has the sign above, unsigned or not.  */ \
	  if ((MODE) == SImode)			\
	    (UNSIGNEDP) = 0;			\
	  (MODE) = word_mode;			\
	}					\
    }						\
  while (0)

/* Types.  */

#define SHORT_TYPE_SIZE 16
#define INT_TYPE_SIZE 32
#define LONG_TYPE_SIZE BITS_PER_WORD
#define LONG_LONG_TYPE_SIZE 64
#define DEFAULT_SIGNED_CHAR 0
#undef SIZE_TYPE
#define SIZE_TYPE (ISA_WIDE ? "long unsigned int" : "unsigned int")
#undef PTRDIFF_TYPE
#define PTRDIFF_TYPE (ISA_WIDE ? "long int" : "int")
#undef WCHAR_TYPE
#define WCHAR_TYPE "int"
#undef WCHAR_TYPE_SIZE
#define WCHAR_TYPE_SIZE 32

/* Registers: those of the set, those only for floating-point numbers if it has
   any, then two that are gone in the end.  */

#define ISA_FIRST_NUMBER ISA_REGISTERS
#define ISA_NUMBER_REGNO_P(REGNO) \
  (ISA_NUMBERS && IN_RANGE ((int) (REGNO), ISA_FIRST_NUMBER, \
			    ISA_FIRST_NUMBER + ISA_NUMBERS - 1))
#define ARG_POINTER_REGNUM (ISA_REGISTERS + ISA_NUMBERS)
#define FRAME_POINTER_REGNUM (ISA_REGISTERS + ISA_NUMBERS + 1)
#define FIRST_PSEUDO_REGISTER (ISA_REGISTERS + ISA_NUMBERS + 2)

/* Are there instructions for floating-point numbers of this mode?  */
#define ISA_NUMBER_MODE_P(MODE) \
  (((MODE) == HFmode && ISA_HAVE_HF) || ((MODE) == SFmode && ISA_HAVE_SF) \
   || ((MODE) == DFmode && ISA_HAVE_DF))
#define ISA_COMPARE_MODE_P(MODE) \
  (((MODE) == HFmode && ISA_HAVE_COMPARE_HF) \
   || ((MODE) == SFmode && ISA_HAVE_COMPARE_SF) \
   || ((MODE) == DFmode && ISA_HAVE_COMPARE_DF))
/* And registers only for them?  */
#define ISA_OWN_MODE_P(MODE) (ISA_NUMBERS && ISA_NUMBER_MODE_P (MODE))
/* Or do these at least hold them between functions?  */
#define ISA_HELD_MODE_P(MODE) \
  (ISA_OWN_MODE_P (MODE) || (isa_is_hard && (MODE) == HFmode))
#define STACK_POINTER_REGNUM ISA_STACK_POINTER
#define HARD_FRAME_POINTER_REGNUM ISA_FRAME_POINTER
#define STATIC_CHAIN_REGNUM ISA_STATIC_CHAIN

#define REGISTER_NAMES { ISA_REGISTER_NAMES, ISA_NUMBER_NAMES "?ap", "?fp" }
#define ADDITIONAL_REGISTER_NAMES { ISA_MORE_NAMES ISA_NUMBER_MORE_NAMES }
#define FIXED_REGISTERS { ISA_FIXED, ISA_NUMBER_FIXED 1, 1 }
#define CALL_USED_REGISTERS { ISA_CALL_USED, ISA_NUMBER_CALL_USED 1, 1 }
#define REG_ALLOC_ORDER \
  { ISA_ALLOCATION_ORDER, ISA_NUMBER_ORDER ARG_POINTER_REGNUM, FRAME_POINTER_REGNUM }

/* TAIL_REGS, which isa_conditional_register_usage fills: where the address of a
   function may be when our frame is gone.  */
enum reg_class
{
  NO_REGS, TAIL_REGS, GENERAL_REGS, NUMBER_REGS, ALL_REGS, LIM_REG_CLASSES
};
#define N_REG_CLASSES ((int) LIM_REG_CLASSES)
#define REG_CLASS_NAMES \
  { "NO_REGS", "TAIL_REGS", "GENERAL_REGS", "NUMBER_REGS", "ALL_REGS" }
#if ISA_REGISTERS > 32
#error more than 32 registers need REG_CLASS_CONTENTS of more words
#endif
#if ISA_NUMBERS /* 32 of each */
#define REG_CLASS_CONTENTS \
  { { 0, 0, 0 }, { 0, 0, 0 }, { ~0u, 0, 3 }, { 0, ~0u, 0 }, { ~0u, ~0u, 3 } }
#else
#define REG_CLASS_CONTENTS \
  { { 0, 0 }, { 0, 0 }, { ~0u, ~0u }, { 0, 0 }, { ~0u, ~0u } }
#endif
#define REGNO_REG_CLASS(REGNO) \
  (ISA_NUMBER_REGNO_P (REGNO) ? NUMBER_REGS \
   : TEST_HARD_REG_BIT (reg_class_contents[TAIL_REGS], REGNO) \
   ? TAIL_REGS : GENERAL_REGS)
#define BASE_REG_CLASS GENERAL_REGS
#define INDEX_REG_CLASS NO_REGS
#define REGNO_OK_FOR_INDEX_P(REGNO) 0
#define REGNO_OK_FOR_BASE_P(REGNO) \
  ((REGNO) < FIRST_PSEUDO_REGISTER \
   || (unsigned) reg_renumber[REGNO] < FIRST_PSEUDO_REGISTER)
#define MAX_REGS_PER_ADDRESS 1

/* The frame.  From the top: arguments on the stack; registers that held
   arguments, if the function takes a variable number; saved registers;
   variables; arguments for the functions it calls.  */

#define STACK_GROWS_DOWNWARD 1
#define FRAME_GROWS_DOWNWARD 1
#define ACCUMULATE_OUTGOING_ARGS 1
#define STACK_POINTER_OFFSET 0
#define FIRST_PARM_OFFSET(FNDECL) 0
#define EXIT_IGNORE_STACK 1
#define ELIMINABLE_REGS \
  { { ARG_POINTER_REGNUM, STACK_POINTER_REGNUM }, \
    { ARG_POINTER_REGNUM, HARD_FRAME_POINTER_REGNUM }, \
    { FRAME_POINTER_REGNUM, STACK_POINTER_REGNUM }, \
    { FRAME_POINTER_REGNUM, HARD_FRAME_POINTER_REGNUM } }
#define INITIAL_ELIMINATION_OFFSET(FROM, TO, OFFSET) \
  ((OFFSET) = isa_initial_elimination_offset (FROM, TO))
#define RETURN_ADDR_RTX isa_return_addr
#define INCOMING_RETURN_ADDR_RTX gen_rtx_REG (Pmode, ISA_RETURN_ADDRESS)
#define DWARF_FRAME_RETURN_COLUMN ISA_RETURN_ADDRESS
#define DWARF2_DEBUGGING_INFO 1

/* To return to an exception's handler: what it reads, and how much further up
   its frame is.  */
#define EH_RETURN_DATA_REGNO(N) \
  ((N) < 4 ? ISA_FIRST_ARGUMENT + (N) : INVALID_REGNUM)
#define EH_RETURN_STACKADJ_RTX gen_rtx_REG (Pmode, ISA_FIRST_ARGUMENT + 4)

/* Calls.  */

typedef struct
{
  int words; /* registers for arguments that are taken */
  int numbers; /* and those for floating-point numbers */
} CUMULATIVE_ARGS;
#define INIT_CUMULATIVE_ARGS(CUM, FNTYPE, LIBNAME, FNDECL, N_NAMED_ARGS) \
  ((CUM).words = (CUM).numbers = 0)
#define FUNCTION_ARG_REGNO_P(REGNO) \
  (IN_RANGE (REGNO, ISA_FIRST_ARGUMENT, ISA_FIRST_ARGUMENT + ISA_ARGUMENTS - 1) \
   || (isa_is_hard \
       && IN_RANGE (REGNO, ISA_FIRST_HARD_ARGUMENT, \
		    ISA_FIRST_HARD_ARGUMENT + ISA_HARD_ARGUMENTS - 1)))
#define DEFAULT_PCC_STRUCT_RETURN 0
#define FUNCTION_PROFILER(FILE, LABELNO) \
  sorry ("profiling is not supported for this target")
/* Four instructions and two words.  */
#define TRAMPOLINE_SIZE (4 * ISA_BYTES + 2 * UNITS_PER_WORD)
#define EPILOGUE_USES(REGNO) isa_epilogue_uses (REGNO)
#define HARD_REGNO_RENAME_OK(FROM, TO) isa_hard_regno_rename_ok (FROM, TO)
/* libgcc's __clear_cache.  */
#define CLEAR_INSN_CACHE(BEG, END) __builtin___clear_cache (BEG, END)
#define TRAMPOLINE_ALIGNMENT BITS_PER_WORD

/* Code.  */

#define Pmode word_mode
/* Is an address made from its distance to the code that needs it?  */
#define ISA_BY_DISTANCE (flag_pic || isa_is_near)
#define FUNCTION_MODE SImode
/* Absolute addresses are of the code model medlow, which has the sign above.  */
#define CASE_VECTOR_MODE SImode
/* Distances from the table, if the code runs at any address.  The assembler knows
   them, as the table is in the same section.  */
#define CASE_VECTOR_PC_RELATIVE ISA_BY_DISTANCE
#define JUMP_TABLES_IN_TEXT_SECTION ISA_BY_DISTANCE
#define ASM_PREFERRED_EH_DATA_FORMAT(CODE, GLOBAL)			\
  (!flag_pic ? DW_EH_PE_absptr						\
   : ((GLOBAL) ? DW_EH_PE_indirect : 0) | DW_EH_PE_pcrel | DW_EH_PE_sdata4)
#define MOVE_MAX UNITS_PER_WORD
#define SLOW_BYTE_ACCESS 1
/* Several numbers of BITS in a register, and comparisons of them.  */
#define ISA_VECTOR_MODE_P(MODE)						\
  (GET_MODE_CLASS (MODE) == MODE_VECTOR_INT				\
   && GET_MODE_SIZE (MODE) == UNITS_PER_WORD				\
   && (GET_MODE_UNIT_BITSIZE (MODE) == 8 ? ISA_PACKED_8			\
       : GET_MODE_UNIT_BITSIZE (MODE) == 16 ? ISA_PACKED_16		\
       : GET_MODE_UNIT_BITSIZE (MODE) == 32				\
	 && (ISA_WIDE ? ISA_PACKED_32 : ISA_PACKED_SUM)))
#define ISA_COMPARES_MODE_P(MODE)					\
  (GET_MODE_UNIT_BITSIZE (MODE) == 8 ? ISA_PACKED_COMPARES_8		\
   : GET_MODE_UNIT_BITSIZE (MODE) == 16 ? ISA_PACKED_COMPARES_16	\
   : ISA_WIDE && ISA_PACKED_COMPARES_32)
/* Loads and stores that then change their address, of some size.  */
#define ISA_MOVES (ISA_MOVES_8 || ISA_MOVES_16 || ISA_MOVES_32 || ISA_MOVES_64)
#define HAVE_POST_INCREMENT ISA_MOVES
#define HAVE_POST_DECREMENT ISA_MOVES
#define HAVE_POST_MODIFY_DISP ISA_MOVES
#define NO_FUNCTION_CSE 1
#define WORD_REGISTER_OPERATIONS 1
#define STORE_FLAG_VALUE 1
#define SHIFT_COUNT_TRUNCATED ISA_SHIFT_TRUNCATES
#define CLZ_DEFINED_VALUE_AT_ZERO(MODE, VALUE)				\
  ((VALUE) = GET_MODE_BITSIZE (MODE), ISA_COUNTS_LEADING ? 2 : 0)
#define CTZ_DEFINED_VALUE_AT_ZERO(MODE, VALUE)				\
  ((VALUE) = GET_MODE_BITSIZE (MODE), ISA_COUNTS_TRAILING ? 2 : 0)
#define BRANCH_COST(SPEED_P, PREDICTABLE_P) isa_branch_cost (SPEED_P)
#define LOAD_EXTEND_OP(MODE) isa_load_extend (MODE)
#define LOGICAL_OP_NON_SHORT_CIRCUIT 0

/* Loads that extend one way may be missing.  */
#if ISA_HAVE_U8
#define ISA_LOAD_TEXT_8 ISA_TEXT_LOAD_U8
#else
#define ISA_LOAD_TEXT_8 ISA_TEXT_LOAD_S8
#define ISA_TEXT_LOAD_U8 ""
#endif
#if ISA_HAVE_U16
#define ISA_LOAD_TEXT_16 ISA_TEXT_LOAD_U16
#else
#define ISA_LOAD_TEXT_16 ISA_TEXT_LOAD_S16
#define ISA_TEXT_LOAD_U16 ""
#endif
#if !ISA_HAVE_S8
#define ISA_TEXT_LOAD_S8 ""
#endif
#if !ISA_HAVE_S16
#define ISA_TEXT_LOAD_S16 ""
#endif
#if ISA_WIDE
#define ISA_LOAD_TEXT_64 ISA_TEXT_LOAD64
#define ISA_TEXT_LOAD_WORD ISA_TEXT_LOAD64
#define ISA_LOAD_TEXT_32 (ISA_HAVE_S32 ? ISA_TEXT_LOAD_S32 : ISA_TEXT_LOAD_U32)
#if !ISA_HAVE_S32
#define ISA_TEXT_LOAD_S32 ""
#elif !ISA_HAVE_U32
#define ISA_TEXT_LOAD_U32 ""
#endif
#else
/* So that patterns for DImode compile, which none uses.  */
#define ISA_HAVE_S32 0
#define ISA_HAVE_U32 0
#define ISA_TEXT_LOAD_S32 ""
#define ISA_TEXT_LOAD_U32 ""
#define ISA_TEXT_SIGN_WORD ""
#define ISA_TEXT_SHIFT_RIGHT_WORD ""
#define ISA_LOAD_TEXT_64 ""
#define ISA_TEXT_STORE64 ""
#define ISA_TEXT_LOAD_WORD ISA_TEXT_LOAD32
#define ISA_LOAD_TEXT_32 ISA_TEXT_LOAD32
#endif

/* What loads of less than a register do above it.  */
#define isa_load_extend(MODE)				\
  ((MODE) == QImode ? (ISA_HAVE_U8 ? ZERO_EXTEND : SIGN_EXTEND)	\
   : (MODE) == HImode ? (ISA_HAVE_U16 ? ZERO_EXTEND : SIGN_EXTEND) \
   : ISA_WIDE && (MODE) == SImode					\
   ? (ISA_HAVE_S32 ? SIGN_EXTEND : ZERO_EXTEND)			\
   : UNKNOWN)

/* Text.  */

#undef ASM_APP_ON
#define ASM_APP_ON ""
#undef ASM_APP_OFF
#define ASM_APP_OFF ""
#define ASM_COMMENT_START "#"
#define LOCAL_LABEL_PREFIX "."
#define GLOBAL_ASM_OP "\t.globl\t"
#define TEXT_SECTION_ASM_OP "\t.text"
#define DATA_SECTION_ASM_OP "\t.data"
#undef BSS_SECTION_ASM_OP
#define BSS_SECTION_ASM_OP "\t.bss"
#define ASM_OUTPUT_ALIGN(FILE, LOG)			\
  do							\
    {							\
      if ((LOG) != 0)					\
	fprintf (FILE, "\t.p2align\t%d\n", (int) (LOG));	\
    }							\
  while (0)
#define ASM_OUTPUT_ADDR_DIFF_ELT(FILE, BODY, VALUE, REL) \
  fprintf (FILE, "\t.word\t.L%d-.L%d\n", VALUE, REL)
#define ASM_OUTPUT_ADDR_VEC_ELT(FILE, VALUE) \
  asm_fprintf (FILE, "\t.4byte\t%LL%d\n", VALUE)

struct GTY(()) machine_function
{
  /* Bytes of registers saved for va_arg.  */
  int varargs_size;
};

#endif
