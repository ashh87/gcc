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

#define IN_TARGET_CODE 1

#include "config.h"
#include "system.h"
#include "coretypes.h"
#include "backend.h"
#include "target.h"
#include "rtl.h"
#include "rtl-iter.h"
#include "tree.h"
#include "stringpool.h"
#include "attribs.h"
#include "df.h"
#include "memmodel.h"
#include "tm_p.h"
#include "optabs.h"
#include "regs.h"
#include "emit-rtl.h"
#include "recog.h"
#include "diagnostic-core.h"
#include "output.h"
#include "insn-attr.h"
#include "alias.h"
#include "fold-const.h"
#include "stor-layout.h"
#include "varasm.h"
#include "calls.h"
#include "explow.h"
#include "expmed.h"
#include "expr.h"
#include "function.h"
#include "cfghooks.h"
#include "cfgrtl.h"
#include "builtins.h"
#include "tm-constrs.h"
#include "hw-doloop.h"
#include "opts.h"

/* This file should be included last.  */
#include "target-def.h"

/* How long instructions take on a processor that we can schedule for.  hls-isa
   writes the numbers.  */

struct isa_time
{
  unsigned short latency; /* Cycles to the first that can use the result.  */
  unsigned short busy;    /* Cycles in which nothing can follow it.  */
};

struct isa_timing
{
  const char *name;
  /* Of a jump, or a branch that is taken: the cycles that are lost.  */
  int jump;
  /* Latencies; 0 if there is no such instruction.  */
  int multiply, divide, number, number_divide;
  /* First that of a load.  */
  isa_time times[ISA_INSTRUCTIONS + 1];
};

static const isa_timing isa_timings[] = { ISA_TIMINGS };
static const isa_timing *isa_tune;

static machine_function *
isa_init_machine_status (void)
{
  return ggc_cleared_alloc<machine_function> ();
}

static void
isa_option_override (void)
{
  init_machine_status = isa_init_machine_status;
  if (isa_is_hard && !ISA_HARD_ARGUMENTS)
    {
      error ("%<-mfloat-abi=hard%>: the instruction set has no such ABI");
      isa_is_hard = 0;
    }
  isa_tune = &isa_timings[0];
  if (isa_tune_name)
    {
      auto_vec<const char *> names;
      isa_tune = NULL;
      for (const isa_timing &timing : isa_timings)
	{
	  names.safe_push (timing.name);
	  if (!strcmp (timing.name, isa_tune_name))
	    isa_tune = &timing;
	}
      if (!isa_tune)
	{
	  char *list;
	  const char *hint
	    = candidates_list_and_hint (isa_tune_name, list, names);
	  error ("no processor %qs for %<-mtune=%>", isa_tune_name);
	  if (hint)
	    inform (UNKNOWN_LOCATION, "there are: %s; did you mean %qs?", list,
		    hint);
	  else
	    inform (UNKNOWN_LOCATION, "there are: %s", list);
	  XDELETEVEC (list);
	  isa_tune = &isa_timings[0];
	}
    }
  /* What is moved up to wait for less must not cost registers.  */
  SET_OPTION_IF_UNSET (&global_options, &global_options_set,
		       flag_sched_pressure, 1);
  if (flag_pic && !ISA_HAVE_PIC)
    {
      sorry ("position-independent code is not supported for this target");
      flag_pic = 0;
    }
  if (isa_is_near && !ISA_HAVE_PIC)
    {
      sorry ("%<-mcmodel=medany%> is not supported for this target");
      isa_is_near = 0;
    }
  /* Units that take subnormal numbers for zero: constants, and the macros such
     as __FLT_HAS_DENORM__, are the same.  */
#ifdef ISA_FLUSHES_HF
  static real_format half;
  half = *REAL_MODE_FORMAT (HFmode);
  half.has_denorm = false;
  REAL_MODE_FORMAT (HFmode) = &half;
#endif
#ifdef ISA_FLUSHES_SF
  static real_format single;
  single = *REAL_MODE_FORMAT (SFmode);
  single.has_denorm = false;
  REAL_MODE_FORMAT (SFmode) = &single;
#endif
#ifdef ISA_FLUSHES_DF
  static real_format twice;
  twice = *REAL_MODE_FORMAT (DFmode);
  twice.has_denorm = false;
  REAL_MODE_FORMAT (DFmode) = &twice;
#endif
}

/* Constants and addresses.  */

/* X is a thread-local variable, or some bytes from one: no address, but the
   way to it in isa_legitimize_tls.  */

static bool
isa_tls_p (const_rtx x)
{
  if (GET_CODE (x) == CONST)
    x = XEXP (x, 0);
  if (GET_CODE (x) == PLUS)
    x = XEXP (x, 0);
  return SYMBOL_REF_P (x) && SYMBOL_REF_TLS_MODEL (x) != TLS_MODEL_NONE;
}

static bool
isa_mentions_tls_p (const_rtx x)
{
  subrtx_iterator::array_type array;
  FOR_EACH_SUBRTX (iter, array, x, ALL)
    if (SYMBOL_REF_P (*iter)
	&& SYMBOL_REF_TLS_MODEL (*iter) != TLS_MODEL_NONE)
      return true;
  return false;
}

/* How far a thread-local variable, or some bytes from it, is from the thread
   pointer.  */

bool
isa_thread_offset_p (const_rtx x)
{
  if (GET_CODE (x) == CONST)
    x = XEXP (x, 0);
  if (GET_CODE (x) == PLUS && CONST_INT_P (XEXP (x, 1)))
    x = XEXP (x, 0);
  return GET_CODE (x) == UNSPEC && XINT (x, 1) == UNSPEC_THREAD_OFFSET;
}

/* A number that the linker knows: a symbol, or some bytes from one; or how far
   a thread-local variable is from the thread pointer.  */

bool
isa_symbolic_p (const_rtx x)
{
  if (GET_CODE (x) == CONST)
    {
      if (isa_thread_offset_p (x))
	return true;
      x = XEXP (x, 0);
      if (GET_CODE (x) != PLUS || !CONST_INT_P (XEXP (x, 1)))
	return false;
      x = XEXP (x, 0);
    }
  if (isa_tls_p (x))
    return false;
  return SYMBOL_REF_P (x) || GET_CODE (x) == LABEL_REF;
}

/* The part of VALUE that an instruction adds after the upper part.  */

static HOST_WIDE_INT
isa_low_part (HOST_WIDE_INT value)
{
  return sext_hwi (value, ISA_LOW_BITS);
}

/* What makes a number: first one that an instruction loads, then steps.  */

struct isa_number
{
  HOST_WIDE_INT start;
  int count = 0;
  /* Added, as an int or not; or shifted by so much.  At most each 12 bits need two
     of these.  */
  struct { rtx_code code; int by; } steps[16];

  void step (rtx_code code, int by)
  {
    gcc_assert (count < (int) ARRAY_SIZE (steps));
    steps[count++] = { code, by };
  }
};

static bool
isa_is_loaded (HOST_WIDE_INT value)
{
  rtx x = GEN_INT (value);
  return satisfies_constraint_I (x) || satisfies_constraint_U (x);
}

static isa_number
isa_make_number (HOST_WIDE_INT value)
{
  isa_number made;
  if (isa_is_loaded (value))
    {
      made.start = value;
      return made;
    }
  HOST_WIDE_INT low = isa_low_part (value);
  if (value == sext_hwi (value, 32))
    {
      /* The upper part may be 2^31, which is loaded with that sign: the sum of
	 32 bits is right.  */
      made.start = sext_hwi (value - low, 32);
      made.step (made.start == value - low ? PLUS : SS_PLUS, low);
      return made;
    }
  if (low != 0)
    {
      made = isa_make_number ((unsigned HOST_WIDE_INT) value - low);
      made.step (PLUS, low);
      return made;
    }
  int zeros = ctz_hwi (value);
  HOST_WIDE_INT rest = value >> zeros;
  if (zeros >= ISA_UPPER_ZEROS && !isa_is_loaded (rest)
      && isa_is_loaded (value >> (zeros - ISA_UPPER_ZEROS)))
    {
      zeros -= ISA_UPPER_ZEROS;
      rest = value >> zeros;
    }
  made = isa_make_number (rest);
  made.step (ASHIFT, zeros);
  return made;
}

/* The best way to make VALUE.  With zeros at the top, it may be the upper part of
   something simpler.  */

static isa_number
isa_best_number (HOST_WIDE_INT value)
{
  isa_number best = isa_make_number (value);
  if (value > 0 && best.count > 1)
    {
      int zeros = clz_hwi (value);
      unsigned HOST_WIDE_INT top = (unsigned HOST_WIDE_INT) value << zeros;
      for (HOST_WIDE_INT rest : { top, top | ((HOST_WIDE_INT_1U << zeros) - 1) })
	{
	  isa_number other = isa_make_number (rest);
	  if (other.count + 1 < best.count)
	    {
	      other.step (LSHIFTRT, zeros);
	      best = other;
	    }
	}
    }
  return best;
}

/* How many instructions load VALUE.  */

static int
isa_constant_cost (HOST_WIDE_INT value)
{
  return ISA_WIDE ? 1 + isa_best_number (value).count : 1 + !isa_is_loaded (value);
}

/* Operations of registers, whatever their size.  */

#if ISA_WIDE
#define isa_or gen_iordi3
#define isa_shift_left gen_ashldi3
#define isa_shift_right gen_lshrdi3
#define isa_shift_signed gen_ashrdi3
#define isa_cbranch gen_cbranchdi4
#else
#define isa_or gen_iorsi3
#define isa_shift_left gen_ashlsi3
#define isa_shift_right gen_lshrsi3
#define isa_shift_signed gen_ashrsi3
#define isa_cbranch gen_cbranchsi4
#endif

rtx
isa_add (rtx to, rtx a, rtx b)
{
#if ISA_WIDE
  return gen_adddi3 (to, a, b);
#else
  return gen_addsi3 (to, a, b);
#endif
}

/* TO = VALUE, for registers of 64 bits.  */

static void
isa_load_number (rtx to, HOST_WIDE_INT value)
{
#if ISA_WIDE
  isa_number number = isa_best_number (value);
  rtx from = number.count && can_create_pseudo_p () ? gen_reg_rtx (DImode) : to;
  rtx_insn *insn = emit_insn (gen_rtx_SET (from, GEN_INT (number.start)));

  for (int i = 0; i < number.count; i++)
    {
      rtx next = (i + 1 < number.count && can_create_pseudo_p ()
		  ? gen_reg_rtx (DImode) : to);
      rtx by = GEN_INT (number.steps[i].by);
      switch (number.steps[i].code)
	{
	case PLUS:
	  insn = emit_insn (gen_adddi3 (next, from, by));
	  break;
	case SS_PLUS:
	  insn = emit_insn (gen_addsi3_extended (next, gen_lowpart (SImode, from),
						 by));
	  break;
	case ASHIFT:
	  insn = emit_insn (gen_ashldi3 (next, from, by));
	  break;
	default:
	  insn = emit_insn (gen_lshrdi3 (next, from, by));
	  break;
	}
      from = next;
    }
  if (number.count)
    set_unique_reg_note (insn, REG_EQUAL, GEN_INT (value));
#else
  (void) to;
  (void) value;
  gcc_unreachable ();
#endif
}

static bool
isa_legitimate_constant_p (machine_mode mode, rtx x)
{
  switch (GET_CODE (x))
    {
    case CONST_INT:
      return true;
    case CONST_VECTOR:
      return x == CONST0_RTX (mode);
    case CONST_DOUBLE:
      return (mode == SFmode || mode == HFmode || (ISA_WIDE && mode == DFmode)
	      || x == CONST0_RTX (mode));
    case CONST:
      /* That takes a second register: not something to make again anywhere.  */
      if (flag_pic && SYMBOL_REF_P (XEXP (XEXP (x, 0), 0))
	  && !SYMBOL_REF_LOCAL_P (XEXP (XEXP (x, 0), 0)))
	return false;
      return isa_symbolic_p (x);
    default:
      return isa_symbolic_p (x);
    }
}

/* Instructions make these; they are never better in memory.  */

static bool
isa_cannot_force_const_mem (machine_mode, rtx x)
{
  return (CONST_INT_P (x) || GET_CODE (x) == HIGH || isa_symbolic_p (x)
	  || isa_mentions_tls_p (x));
}

static bool
isa_base_register_p (const_rtx x, bool strict_p)
{
  if (!strict_p && SUBREG_P (x))
    x = SUBREG_REG (x);
  if (!REG_P (x))
    return false;
  return HARD_REGISTER_P (x) || !strict_p || REGNO_OK_FOR_BASE_P (REGNO (x));
}

/* An address that the access changes afterwards.  */

static bool
isa_moves_p (const_rtx address)
{
  return (GET_CODE (address) == POST_INC || GET_CODE (address) == POST_DEC
	  || (GET_CODE (address) == POST_MODIFY
	      && GET_CODE (XEXP (address, 1)) == PLUS));
}

/* Do all loads and stores of MODE have a form that does that?  */

static bool
isa_moving_mode_p (machine_mode mode)
{
  if (ISA_VECTOR_MODE_P (mode))
    mode = word_mode;
  switch (mode)
    {
    case E_QImode:
      return ISA_MOVES_8;
    case E_HImode:
      return ISA_MOVES_16;
    case E_SImode:
      return ISA_MOVES_32;
    case E_DImode:
      return ISA_WIDE && ISA_MOVES_64;
    default:
      return false;
    }
}

/* The register of an address of something of MODE, and what is added to it:
   before the access, or if that changes the register, afterwards.  */

static void
isa_split_address (machine_mode mode, rtx address, rtx *base, rtx *offset)
{
  *base = address;
  *offset = const0_rtx;
  if (GET_CODE (address) == PLUS || GET_CODE (address) == LO_SUM)
    {
      *base = XEXP (address, 0);
      *offset = XEXP (address, 1);
    }
  else if (isa_moves_p (address))
    {
      HOST_WIDE_INT size = GET_MODE_SIZE (mode);
      *base = XEXP (address, 0);
      *offset = (GET_CODE (address) == POST_MODIFY
		 ? XEXP (XEXP (address, 1), 1)
		 : GEN_INT (GET_CODE (address) == POST_INC ? size : -size));
    }
}

/* How a load or store is written: PLAIN, or MOVING if it changes the address.  */

const char *
isa_access (rtx memory, const char *plain, const char *moving)
{
  return isa_moves_p (XEXP (memory, 0)) ? moving : plain;
}

/* A register, one with a number, or one with the lower part of a symbol; or a
   register that the access moves.  */

static bool
isa_legitimate_address_p (machine_mode mode, rtx x, bool strict_p,
			  code_helper = ERROR_MARK)
{
  if (isa_base_register_p (x, strict_p))
    return true;
  if (GET_CODE (x) == PLUS)
    {
      /* The last word must be in reach too.  */
      HOST_WIDE_INT size
	= mode == BLKmode || mode == VOIDmode ? 1 : GET_MODE_SIZE (mode);
      return (isa_base_register_p (XEXP (x, 0), strict_p)
	      && CONST_INT_P (XEXP (x, 1))
	      && INTVAL (XEXP (x, 1)) >= ISA_OFFSET_MIN
	      && INTVAL (XEXP (x, 1)) + size - 1 <= ISA_OFFSET_MAX);
    }
  if (isa_moves_p (x))
    {
      rtx base, by;
      isa_split_address (mode, x, &base, &by);
      return (isa_moving_mode_p (mode)
	      && isa_base_register_p (base, strict_p)
	      && CONST_INT_P (by)
	      && IN_RANGE (INTVAL (by), ISA_MOVES_MIN, ISA_MOVES_MAX));
    }
  /* The next word may have another upper part.  */
  return (GET_CODE (x) == LO_SUM
	  && mode != BLKmode
	  && GET_MODE_SIZE (mode) <= UNITS_PER_WORD
	  && isa_base_register_p (XEXP (x, 0), strict_p)
	  && isa_symbolic_p (XEXP (x, 1)));
}

/* A register for new values: TEMP once there can be no more pseudos.  */

static rtx
isa_new_register (rtx temp)
{
  return can_create_pseudo_p () ? gen_reg_rtx (Pmode) : temp;
}

/* X, a symbolic address, in a register: by its distance from the code, so it is
   not the sum of two numbers.  In position-independent code, a symbol that may
   come from another file has its address in the global offset table.  The
   register is TEMP if there can be no more pseudos.  */

static rtx
isa_load_symbol (rtx x, rtx temp)
{
  rtx symbol = x, to = isa_new_register (temp);
  HOST_WIDE_INT more = 0;

  if (GET_CODE (x) == CONST)
    {
      more = INTVAL (XEXP (XEXP (x, 0), 1));
      symbol = XEXP (XEXP (x, 0), 0);
    }
  if (!flag_pic || LABEL_REF_P (symbol) || SYMBOL_REF_LOCAL_P (symbol))
    {
      emit_insn (gen_isa_local_address (to, x));
      return to;
    }
  emit_insn (gen_isa_global_address (to, symbol));
  if (more == 0)
    return to;
  if (satisfies_constraint_Q (GEN_INT (more)))
    return plus_constant (Pmode, to, more);
  /* isa_expand_move does not let it come so far with a single register.  */
  return gen_rtx_PLUS (Pmode, to, force_reg (Pmode, gen_int_mode (more, Pmode)));
}

/* X, a symbolic address, as the sum of its two parts.  */

static rtx
isa_split_symbol (rtx x, rtx temp)
{
  rtx high = isa_new_register (temp);
  emit_insn (gen_rtx_SET (high, gen_rtx_HIGH (Pmode, copy_rtx (x))));
  return gen_rtx_LO_SUM (Pmode, high, x);
}

rtx
isa_thread_pointer (void)
{
  return gen_rtx_REG (Pmode, ISA_THREAD_POINTER);
}

/* The address of X, a thread-local variable, as a register and the lower part
   of its offset.  A program and what is loaded with it have their variables at
   the same places for every thread, as offsets that are known or in the global
   offset table.  A library may come later: what is there only says which
   variable it is, and __tls_get_addr where the thread has it.  */

static rtx
isa_legitimize_tls (rtx x)
{
  HOST_WIDE_INT more = 0;
  rtx base;

  if (GET_CODE (x) == CONST)
    x = XEXP (x, 0);
  if (GET_CODE (x) == PLUS)
    {
      more = INTVAL (XEXP (x, 1));
      x = XEXP (x, 0);
    }
  if (flag_pic && SYMBOL_REF_TLS_MODEL (x) != TLS_MODEL_LOCAL_EXEC)
    {
      rtx offset = gen_reg_rtx (Pmode);
      base = gen_reg_rtx (Pmode);
      if (ISA_HAVE_THREAD_PLACE
	  && SYMBOL_REF_TLS_MODEL (x) != TLS_MODEL_INITIAL_EXEC)
	{
	  start_sequence ();
	  emit_insn (gen_isa_thread_place (offset, x));
	  rtx value
	    = emit_library_call_value (init_one_libfunc ("__tls_get_addr"),
				       NULL_RTX, LCT_CONST, Pmode, offset, Pmode);
	  emit_libcall_block (end_sequence (), base, value, x);
	}
      else
	{
	  if (!ISA_HAVE_THREAD_OFFSET)
	    sorry ("thread-local variables in position-independent code");
	  emit_insn (gen_isa_thread_offset (offset, x));
	  emit_insn (isa_add (base, offset, isa_thread_pointer ()));
	}
      if (!satisfies_constraint_Q (GEN_INT (more)))
	return gen_rtx_PLUS (Pmode, base,
			     force_reg (Pmode, gen_int_mode (more, Pmode)));
      return plus_constant (Pmode, base, more);
    }
  x = gen_rtx_UNSPEC (Pmode, gen_rtvec (1, x), UNSPEC_THREAD_OFFSET);
  x = plus_constant (Pmode, gen_rtx_CONST (Pmode, x), more);
  x = isa_split_symbol (x, NULL_RTX);
  base = gen_reg_rtx (Pmode);
  emit_insn (isa_add (base, XEXP (x, 0), isa_thread_pointer ()));
  return gen_rtx_LO_SUM (Pmode, base, XEXP (x, 1));
}

static rtx
isa_legitimize_address (rtx x, rtx, machine_mode mode)
{
  if (isa_tls_p (x))
    {
      x = isa_legitimize_tls (x);
      return isa_legitimate_address_p (mode, x, false) ? x : force_reg (Pmode, x);
    }
  if (isa_symbolic_p (x))
    {
      x = (ISA_BY_DISTANCE && !isa_thread_offset_p (x) ? isa_load_symbol (x, NULL_RTX)
	   : isa_split_symbol (x, NULL_RTX));
      return isa_legitimate_address_p (mode, x, false) ? x : force_reg (Pmode, x);
    }
  if (GET_CODE (x) == PLUS && CONST_INT_P (XEXP (x, 1)))
    {
      HOST_WIDE_INT offset = INTVAL (XEXP (x, 1)), low = isa_low_part (offset);
      if (!IN_RANGE (low, ISA_OFFSET_MIN, ISA_OFFSET_MAX - 16))
	low = 0;
      rtx base = force_reg (Pmode, XEXP (x, 0));
      if (offset != low)
	{
	  rtx high = force_reg (Pmode, gen_int_mode (offset - low, Pmode));
	  base = force_reg (Pmode, gen_rtx_PLUS (Pmode, base, high));
	}
      return plus_constant (Pmode, base, low);
    }
  return x;
}

/* The same for frame offsets, during register allocation.  */

static bool
isa_legitimize_address_displacement (rtx *high, rtx *low, poly_int64 poly_offset,
				     machine_mode)
{
  HOST_WIDE_INT offset = poly_offset.to_constant (), rest = isa_low_part (offset);
  if (!IN_RANGE (rest, ISA_OFFSET_MIN, ISA_OFFSET_MAX - 16))
    rest = 0;
  *low = GEN_INT (rest);
  *high = gen_int_mode (offset - rest, Pmode);
  return true;
}

/* Moves and small operations.  */

void
isa_expand_move (machine_mode mode, rtx to, rtx from)
{
  if (mode == HFmode && !ISA_OWN_MODE_P (mode) && REG_P (to)
      && ISA_NUMBER_REGNO_P (REGNO (to)) && can_create_pseudo_p ()
      && !(REG_P (from) && ISA_NUMBER_REGNO_P (REGNO (from))))
    {
      /* To a function: with ones above it.  */
      rtx bits = gen_lowpart (HImode, force_reg (HFmode, from));
      bits = expand_binop (word_mode, ior_optab,
			   convert_to_mode (word_mode, bits, true),
			   gen_int_mode (-65536, word_mode), NULL_RTX, true,
			   OPTAB_DIRECT);
      emit_insn (gen_isa_box (to, gen_lowpart (SImode, bits)));
      return;
    }

  if (!register_operand (to, mode) && !reg_or_0_operand (from, mode))
    from = force_reg (mode, from);

  if (GET_CODE (from) == CONST_VECTOR && !reg_or_0_operand (from, mode))
    {
      from = simplify_gen_subreg (word_mode, from, mode, 0);
      gcc_assert (from && CONST_INT_P (from));
      if (can_create_pseudo_p ())
	emit_move_insn (to, gen_lowpart (mode, force_reg (word_mode, from)));
      else
	isa_expand_move (word_mode, gen_lowpart (word_mode, to), from);
      return;
    }

  if (mode != SImode && mode != word_mode && CONSTANT_P (from)
      && !isa_move_operand (from, mode))
    {
      /* Its bits, as a number.  */
      machine_mode bits = (mode == DFmode ? DImode : mode == SFmode ? SImode
			   : HImode);
      if (SCALAR_FLOAT_MODE_P (mode))
	from = simplify_gen_subreg (bits, from, mode, 0);
      gcc_assert (from && CONST_INT_P (from));
      if (ISA_HELD_MODE_P (mode)
	  || (ISA_WIDE && SCALAR_FLOAT_MODE_P (mode) && can_create_pseudo_p ()))
	{
	  emit_move_insn (to, gen_lowpart (mode, force_reg (bits, from)));
	  return;
	}
      if (mode == DFmode)
	{
	  isa_expand_move (bits, gen_lowpart (bits, to), from);
	  return;
	}
      to = gen_lowpart (SImode, to);
      mode = SImode;
    }

  if (mode == DImode && CONST_INT_P (from) && !isa_move_operand (from, mode))
    {
      isa_load_number (to, INTVAL (from));
      return;
    }
  if (mode == SImode && CONST_INT_P (from) && !isa_move_operand (from, mode))
    {
      HOST_WIDE_INT low = isa_low_part (INTVAL (from));
      rtx high = can_create_pseudo_p () ? gen_reg_rtx (SImode) : to;
      emit_insn (gen_rtx_SET (high, gen_int_mode (INTVAL (from) - low, SImode)));
      rtx_insn *insn = emit_insn (gen_addsi3 (to, high, GEN_INT (low)));
      set_unique_reg_note (insn, REG_EQUAL, from);
      return;
    }
  if (mode == word_mode && isa_tls_p (from))
    from = isa_legitimize_tls (from);
  else if (mode == word_mode && isa_symbolic_p (from))
    from = (ISA_BY_DISTANCE && !isa_thread_offset_p (from)
	    ? isa_load_symbol (from, to)
	    : isa_split_symbol (from, to));
  emit_insn (gen_rtx_SET (to, from));
}

/* Several numbers in a register.

   TO is CODE of all bits of X and Y, with vectors as numbers of a register.  */

void
isa_expand_whole (rtx_code code, rtx to, rtx x, rtx y)
{
  auto whole = [] (rtx x)
    {
      return (CONST_INT_P (x) ? x
	      : gen_lowpart (word_mode, force_reg (GET_MODE (x), x)));
    };
  rtx r = expand_simple_binop (word_mode, code, whole (x), whole (y), NULL_RTX,
			       1, OPTAB_DIRECT);
  emit_move_insn (to, gen_lowpart (GET_MODE (to), r));
}

/* X, of a part of a register, in one with zeros above it.  */

static rtx
isa_alone (machine_mode mode, rtx x)
{
  return convert_to_mode (word_mode, force_reg (mode, x), true);
}

/* All numbers in the vector TO are X.  */

void
isa_expand_same (rtx to, rtx x)
{
  machine_mode mode = GET_MODE (to), inner = GET_MODE_INNER (mode);
  if (CONSTANT_P (x))
    {
      emit_move_insn (to, gen_const_vec_duplicate (mode, x));
      return;
    }
  rtx all = isa_alone (inner, x);
  for (int bits = GET_MODE_BITSIZE (inner); bits < BITS_PER_WORD; bits *= 2)
    {
      rtx up = expand_simple_binop (word_mode, ASHIFT, all, GEN_INT (bits),
				    NULL_RTX, 1, OPTAB_DIRECT);
      all = expand_simple_binop (word_mode, IOR, all, up, NULL_RTX, 1,
				 OPTAB_DIRECT);
    }
  emit_move_insn (to, gen_lowpart (mode, all));
}

/* TO has the numbers of the PARALLEL X.  */

void
isa_expand_vector (rtx to, rtx x)
{
  machine_mode mode = GET_MODE (to), inner = GET_MODE_INNER (mode);
  int count = XVECLEN (x, 0), bits = GET_MODE_BITSIZE (inner);
  bool constant = true, same = true;
  for (int i = 0; i < count; i++)
    {
      constant &= CONST_INT_P (XVECEXP (x, 0, i));
      same &= rtx_equal_p (XVECEXP (x, 0, i), XVECEXP (x, 0, 0));
    }
  if (constant)
    {
      emit_move_insn (to, gen_rtx_CONST_VECTOR (mode, XVEC (x, 0)));
      return;
    }
  if (same)
    {
      isa_expand_same (to, XVECEXP (x, 0, 0));
      return;
    }
  rtx all = isa_alone (inner, XVECEXP (x, 0, count - 1));
  for (int i = count - 2; i >= 0; i--)
    {
      all = expand_simple_binop (word_mode, ASHIFT, all, GEN_INT (bits),
				 NULL_RTX, 1, OPTAB_DIRECT);
      all = expand_simple_binop (word_mode, IOR, all,
				 isa_alone (inner, XVECEXP (x, 0, i)), NULL_RTX,
				 1, OPTAB_DIRECT);
    }
  emit_move_insn (to, gen_lowpart (mode, all));
}

/* TO has ones where CODE holds for the numbers of X and Y, else zeros.  There
   are instructions for =, and for < with signs and without.  */

void
isa_expand_mask (rtx to, rtx_code code, rtx x, rtx y)
{
  bool is_not = false;
  switch (code)
    {
    case NE:
    case GE:
    case GEU:
    case LE:
    case LEU:
      is_not = true;
      code = reverse_condition (code);
      break;
    default:
      break;
    }
  if (code == GT || code == GTU)
    {
      std::swap (x, y);
      code = swap_condition (code);
    }
  gcc_assert (code == EQ || code == LT || code == LTU);
  machine_mode mode = GET_MODE (to);
  rtx mask = is_not ? gen_reg_rtx (mode) : to;
  emit_insn (gen_rtx_SET (mask, gen_rtx_fmt_ee (code, mode, x, y)));
  if (is_not)
    isa_expand_whole (XOR, to, mask, constm1_rtx);
}

/* OPERANDS[0] has the numbers of OPERANDS[1] where the mask OPERANDS[3] has
   ones, and else those of OPERANDS[2].  */

void
isa_expand_masked (rtx *operands)
{
  machine_mode mode = GET_MODE (operands[0]);
  rtx zero = CONST0_RTX (mode), ones = CONSTM1_RTX (mode), yes = operands[1],
      no = operands[2], mask = operands[3];
  if (yes == ones && no == zero)
    emit_move_insn (operands[0], mask);
  else if (no == zero)
    isa_expand_whole (AND, operands[0], yes, mask);
  else if (yes == ones)
    isa_expand_whole (IOR, operands[0], no, mask);
  else
    {
      rtx both = gen_reg_rtx (mode);
      no = force_reg (mode, no);
      isa_expand_whole (XOR, both, yes, no);
      isa_expand_whole (AND, both, both, mask);
      isa_expand_whole (XOR, operands[0], both, no);
    }
}

static bool
isa_vector_mode_supported_p (machine_mode mode)
{
  return ISA_VECTOR_MODE_P (mode);
}

/* What loops are made to compute several of at once.  */

static machine_mode
isa_preferred_simd_mode (scalar_mode mode)
{
  machine_mode vector;
  return (mode_for_vector (mode, UNITS_PER_WORD / GET_MODE_SIZE (mode))
	  .exists (&vector) && ISA_VECTOR_MODE_P (vector)
	  ? vector : word_mode);
}

/* TO, of two registers, is LOW and HIGH.  */

void
isa_expand_pair (rtx to, rtx low, rtx high)
{
  emit_clobber (to);
  emit_move_insn (gen_lowpart (word_mode, to), low);
  emit_move_insn (gen_highpart (word_mode, to), high);
}

/* Does the move of a double in OPERANDS not use a register for floating-point
   numbers, so that it is of two words?  */

bool
isa_split_pair_p (rtx *operands)
{
  for (int i = 0; i < 2; i++)
    if (REG_P (operands[i]) && ISA_NUMBER_REGNO_P (REGNO (operands[i])))
      return false;
  return true;
}

/* Make operands 2 to 5 the moves of the words, in an order in which the first
   leaves the second what it needs.  */

void
isa_split_pair (rtx *operands)
{
  rtx to[2], from[2];
  for (int i = 0; i < 2; i++)
    {
      to[i] = operand_subword (operands[0], i, 1, DFmode);
      from[i] = operand_subword (operands[1], i, 1, DFmode);
    }
  int first = REG_P (to[0]) && reg_overlap_mentioned_p (to[0], from[1]);
  operands[2] = to[first];
  operands[3] = from[first];
  operands[4] = to[!first];
  operands[5] = from[!first];
}

/* Emit TO = FROM if that is one instruction.  */

static bool
isa_try_set (rtx to, rtx from)
{
  start_sequence ();
  rtx_insn *insn = emit_insn (gen_rtx_SET (to, from));
  bool ok = recog_memoized (insn) >= 0;
  rtx_insn *seq = end_sequence ();
  if (ok)
    emit_insn (seq);
  return ok;
}

/* INSN is one of those that become two, and not an instruction like it.  */

bool
isa_two_p (rtx_insn *insn)
{
  return recog_memoized (insn) >= 0 && get_attr_type (insn) == TYPE_TWO;
}

/* TO = FROM, a register of less than a word, extended by shifts.  */

void
isa_split_extend (rtx to, rtx from, bool is_unsigned)
{
  rtx up = GEN_INT (BITS_PER_WORD - GET_MODE_BITSIZE (GET_MODE (from)));
  to = gen_lowpart (word_mode, to);
  emit_insn (isa_shift_left (to, gen_lowpart (word_mode, from), up));
  emit_insn (is_unsigned ? isa_shift_right (to, to, up)
			 : isa_shift_signed (to, to, up));
}

/* Comparisons.  */

/* TO = A CODE B ? 1 : 0 in one instruction, maybe with the sides exchanged.  */

static bool
isa_try_compare (rtx to, rtx_code code, rtx a, rtx b)
{
  if (isa_try_set (to, gen_rtx_fmt_ee (code, word_mode, a, b)))
    return true;
  rtx in = register_operand (b, word_mode) ? b : force_reg (word_mode, b);
  return (isa_try_set (to, gen_rtx_fmt_ee (code, word_mode, a, in))
	  || isa_try_set (to, gen_rtx_fmt_ee (swap_condition (code), word_mode,
					      in, a)));
}

/* X with its sign above, if it is an int in a register that is longer.  */

static rtx
isa_whole (rtx x)
{
  return (GET_MODE (x) == VOIDmode || GET_MODE (x) == word_mode
	  ? x : convert_modes (word_mode, GET_MODE (x), x, 0));
}

/* The same in two or three; with branches if this returns false.  */

bool
isa_expand_cstore (rtx *operands)
{
  rtx to = operands[0], a = isa_whole (operands[2]), b = isa_whole (operands[3]);
  rtx_code code = GET_CODE (operands[1]);

  /* x <= 5 is x < 6.  */
  if (CONST_INT_P (b))
    {
      HOST_WIDE_INT next = trunc_int_for_mode (INTVAL (b) + 1, word_mode);
      rtx_code strict = code == LE || code == GT ? LT : LTU;
      if (code == LE || code == GT
	  ? next > INTVAL (b)
	  : (code == LEU || code == GTU) && next != 0)
	{
	  b = GEN_INT (next);
	  code = code == LE || code == LEU ? strict : reverse_condition (strict);
	}
    }

  if ((code == EQ || code == NE) && b != const0_rtx)
    {
      if (!isa_try_compare (to, code, a, b))
	{
	  a = expand_binop (word_mode, xor_optab, a, b, NULL_RTX, 1, OPTAB_WIDEN);
	  b = const0_rtx;
	}
      else
	return true;
    }
  if (isa_try_compare (to, code, a, b))
    return true;
  rtx opposite = gen_reg_rtx (word_mode);
  if (!isa_try_compare (opposite, reverse_condition (code), a, b))
    return false;
  rtx one = expand_binop (word_mode, xor_optab, opposite, const1_rtx, to, 1,
			  OPTAB_WIDEN);
  if (one != to)
    emit_move_insn (to, one);
  return true;
}

/* TO = A CODE B for floating-point numbers, or the opposite: then the result is
   true.  */

static bool
isa_compare_numbers (rtx to, rtx_code code, rtx a, rtx b)
{
  auto set = [] (rtx to, rtx_code code, rtx a, rtx b)
    {
      emit_insn (gen_rtx_SET (to, gen_rtx_fmt_ee (code, word_mode, a, b)));
    };
  auto both = [&] (rtx_code of, rtx a, rtx b, rtx c, rtx d, optab with)
    {
      rtx x = gen_reg_rtx (word_mode), y = gen_reg_rtx (word_mode);
      set (x, of, a, b);
      set (y, of, c, d);
      rtx all = expand_binop (word_mode, with, x, y, to, 1, OPTAB_DIRECT);
      if (all != to)
	emit_move_insn (to, all);
    };
  switch (code)
    {
    case EQ:
    case NE:
      set (to, EQ, a, b);
      return code == NE;
    case LT:
    case UNGE:
      set (to, LT, a, b);
      return code == UNGE;
    case LE:
    case UNGT:
      set (to, LE, a, b);
      return code == UNGT;
    case GT:
    case UNLE:
      set (to, LT, b, a);
      return code == UNLE;
    case GE:
    case UNLT:
      set (to, LE, b, a);
      return code == UNLT;
    case ORDERED:
    case UNORDERED:
      both (EQ, a, a, b, b, and_optab);
      return code == UNORDERED;
    case LTGT:
    case UNEQ:
      both (LT, a, b, b, a, ior_optab);
      return code == UNEQ;
    default:
      gcc_unreachable ();
    }
}

void
isa_expand_number_cstore (rtx *operands)
{
  rtx to = gen_reg_rtx (word_mode);
  if (isa_compare_numbers (to, GET_CODE (operands[1]), operands[2], operands[3]))
    to = expand_binop (word_mode, xor_optab, to, const1_rtx, operands[0], 1,
		       OPTAB_WIDEN);
  if (to != operands[0])
    emit_move_insn (operands[0], to);
}

void
isa_expand_number_cbranch (rtx *operands)
{
  rtx is = gen_reg_rtx (word_mode);
  rtx_code code = (isa_compare_numbers (is, GET_CODE (operands[0]), operands[1],
					operands[2])
		   ? EQ : NE);
  rtx test = gen_rtx_fmt_ee (code, VOIDmode, is, const0_rtx);
  emit_jump_insn (isa_cbranch (test, is, const0_rtx, operands[3]));
}

static const struct
{
  rtx_code code;
  const char *text;
} isa_branches[] = { ISA_BRANCHES };

static const char *
isa_branch_text (rtx_code code)
{
  for (auto &branch : isa_branches)
    if (branch.code == code)
      return branch.text;
  return NULL;
}

bool
isa_direct_branch_p (rtx_code code)
{
  return isa_branch_text (code) != NULL;
}

/* Whether a branch for CODE can be written, if need be with the opposite one
   around a jump.  */

bool
isa_branch_p (rtx_code code)
{
  return isa_branch_text (code) || isa_branch_text (reverse_condition (code));
}

/* Make the comparison in OPERANDS one that has a branch.  */

void
isa_expand_cbranch (rtx *operands)
{
  rtx_code code = GET_CODE (operands[0]);
  rtx a = isa_whole (operands[1]), b = isa_whole (operands[2]);
  if (!reg_or_0_operand (b, word_mode))
    b = force_reg (word_mode, b);
  if (!isa_branch_text (code) && isa_branch_text (swap_condition (code)))
    {
      std::swap (a, b);
      code = swap_condition (code);
    }
  else if (!isa_branch_p (code))
    {
      rtx swapped = gen_reg_rtx (word_mode);
      rtx all[] = { swapped, gen_rtx_fmt_ee (code, word_mode, a, b), a, b };
      if (!isa_expand_cstore (all))
	sorry ("this instruction set cannot compare for %qs",
	       GET_RTX_NAME (code));
      a = swapped;
      b = force_reg (word_mode, const0_rtx);
      if (ISA_ZERO >= 0)
	b = const0_rtx;
      code = NE;
    }
  operands[0] = gen_rtx_fmt_ee (code, VOIDmode, a, b);
  operands[1] = a;
  operands[2] = b;
}

const char *
isa_output_branch (rtx_insn *insn, rtx *operands)
{
  rtx_code code = GET_CODE (operands[0]);
  const char *direct = isa_branch_text (code);
  if (direct && get_attr_length (insn) == ISA_BYTES)
    return direct;

  auto place = [] (rtx_code_label *label)
    {
      targetm.asm_out.internal_label (asm_out_file, "L",
				      CODE_LABEL_NUMBER (label));
    };
  rtx to = operands[3];
  rtx_code_label *around = gen_label_rtx ();
  const char *opposite = isa_branch_text (reverse_condition (code));
  if (opposite)
    {
      operands[3] = around;
      output_asm_insn (opposite, operands);
    }
  else
    {
      /* To a jump that the other case jumps around.  */
      rtx_code_label *taken = gen_label_rtx ();
      operands[3] = taken;
      output_asm_insn (direct, operands);
      rtx past = around;
      output_asm_insn (ISA_TEXT_JUMP, &past);
      place (taken);
    }
  output_asm_insn (ISA_TEXT_JUMP, &to);
  place (around);
  return "";
}

/* Costs.  */

/* The timing of INSN; of the slowest if it is several.  */

static isa_time
isa_time_of (rtx_insn *insn)
{
  if (recog_memoized (insn) < 0)
    return { 1, 0 };
  int i = get_attr_instruction (insn);
  gcc_checking_assert (i <= ISA_INSTRUCTIONS);
  if (i)
    return isa_tune->times[i];
  return get_attr_type (insn) == TYPE_LOAD ? isa_tune->times[0]
					   : isa_time { 1, 0 };
}

/* TARGET_SCHED_ADJUST_COST: how many cycles after DEP_INSN one can be issued that
   needs its result.  For those in which nothing can follow it, it does not matter
   what comes next.  */

static int
isa_sched_adjust_cost (rtx_insn *insn, int dep_type, rtx_insn *dep_insn,
		       int cost, unsigned int)
{
  if (dep_type != REG_DEP_TRUE || cost == 0)
    return cost;
  /* The address that a load leaves is a sum, there at once.  */
  rtx set = single_set (dep_insn);
  if (set && REG_P (SET_DEST (set)) && find_reg_note (dep_insn, REG_INC, NULL)
      && !reg_overlap_mentioned_p (SET_DEST (set), PATTERN (insn)))
    return 1;
  isa_time time = isa_time_of (dep_insn);
  return MIN (time.latency - time.busy, LONGEST);
}

/* BRANCH_COST: every other branch is taken.  */

int
isa_branch_cost (bool speed)
{
  return speed ? 1 + isa_tune->jump / 2 : 2;
}

/* Is there an instruction for CODE of a register and the number X?  */

static bool
isa_part_of_instruction_p (rtx x, int code)
{
  optab op;
  switch (code)
    {
    case AND:
      op = and_optab;
      break;
    case IOR:
      op = ior_optab;
      break;
    case XOR:
      op = xor_optab;
      break;
    default:
      return false;
    }
  enum insn_code icode = optab_handler (op, word_mode);
  return icode != CODE_FOR_nothing && insn_operand_matches (icode, 2, x);
}

static bool
isa_rtx_costs (rtx x, machine_mode mode, int outer_code, int, int *total,
	       bool speed)
{
  if (ISA_NUMBER_MODE_P (mode))
    switch (GET_CODE (x))
      {
      case PLUS:
      case MINUS:
      case MULT:
      case FMA:
	*total = COSTS_N_INSNS (speed ? isa_tune->number : 1);
	return false;
      case DIV:
      case SQRT:
	*total = COSTS_N_INSNS (speed ? isa_tune->number_divide : 1);
	return false;
      default:
	break;
      }
  switch (GET_CODE (x))
    {
    case SET:
      /* What gives a register its value costs what computes that.  */
      if (!register_operand (SET_DEST (x), word_mode)
	  || !(ARITHMETIC_P (SET_SRC (x)) || UNARY_P (SET_SRC (x))
	       || REG_P (SET_SRC (x)) || GET_CODE (SET_SRC (x)) == IF_THEN_ELSE))
	return false;
      *total = MAX (COSTS_N_INSNS (1),
		    rtx_cost (SET_SRC (x), GET_MODE (SET_DEST (x)), SET, 1,
			      speed));
      return true;
    case IF_THEN_ELSE:
      *total = COSTS_N_INSNS (1);
      return true;
    case POST_MODIFY:
      /* A part of the access, as with POST_INC.  */
      *total = 0;
      return true;
    case CONST_INT:
      if (outer_code == SET)
	*total = COSTS_N_INSNS (isa_constant_cost (INTVAL (x)));
      else if (satisfies_constraint_Q (x)
	       || isa_part_of_instruction_p (x, outer_code))
	*total = 0;
      else
	*total = COSTS_N_INSNS (isa_constant_cost (INTVAL (x)));
      return true;
    case SYMBOL_REF:
    case LABEL_REF:
    case CONST:
      *total = COSTS_N_INSNS (2);
      return true;
    case LSHIFTRT:
      /* The upper half of a product is one instruction.  */
      if (GET_CODE (XEXP (x, 0)) == MULT
	  && GET_MODE_SIZE (mode) == 2 * UNITS_PER_WORD
	  && CONST_INT_P (XEXP (x, 1))
	  && INTVAL (XEXP (x, 1)) == BITS_PER_WORD
	  && optab_handler (smul_highpart_optab, word_mode) != CODE_FOR_nothing)
	{
	  *total = COSTS_N_INSNS (speed ? isa_tune->multiply : 1);
	  return true;
	}
      return false;
    case MULT:
      if (optab_handler (smul_optab, word_mode) == CODE_FOR_nothing)
	*total = COSTS_N_INSNS (speed ? 30 : 4);
      else
	*total = COSTS_N_INSNS (speed ? isa_tune->multiply : 1);
      if (GET_MODE_SIZE (mode) > UNITS_PER_WORD)
	*total *= 3;
      return false;
    case DIV:
    case UDIV:
    case MOD:
    case UMOD:
      *total = COSTS_N_INSNS (!speed ? 4 : isa_tune->divide ? isa_tune->divide
				  : 30);
      return false;
    default:
      return false;
    }
}

/* Emit OPERANDS[0] = OPERANDS[1] ? OPERANDS[2] : OPERANDS[3] without a branch, if
   possible: with instructions that give 0 if a register is 0, or if it is not.  */

bool
isa_expand_choice (rtx *operands)
{
  enum rtx_code code = GET_CODE (operands[1]);
  rtx a = XEXP (operands[1], 0), b = XEXP (operands[1], 1);
  rtx yes = operands[2], no = operands[3], condition;
  if (!can_create_pseudo_p () || GET_MODE (a) != word_mode)
    return false;
  a = force_reg (word_mode, a);
  if (code != EQ && code != NE)
    {
      /* For "less" there is an instruction, for its opposite not always.  */
      if (code == LE || code == LEU || code == GE || code == GEU)
	{
	  code = reverse_condition (code);
	  std::swap (yes, no);
	}
      condition = gen_reg_rtx (word_mode);
      rtx set[4] = { condition, gen_rtx_fmt_ee (code, word_mode, a, b), a, b };
      if (!isa_expand_cstore (set))
	return false;
    }
  else if (b == const0_rtx)
    condition = a;
  else /* A difference is as good as a comparison.  */
    condition = force_reg (word_mode, expand_simple_binop (word_mode, XOR, a, b,
							NULL_RTX, 0,
							OPTAB_WIDEN));
  if (code == EQ)
    std::swap (yes, no);
  if (rtx_equal_p (no, condition))
    no = const0_rtx;
  auto zero_if = [&] (enum rtx_code when, rtx otherwise, rtx to)
    {
      rtx test = gen_rtx_fmt_ee (when, word_mode, condition, const0_rtx);
      otherwise = force_reg (word_mode, otherwise);
      emit_insn (gen_rtx_SET (to, gen_rtx_IF_THEN_ELSE (word_mode, test, const0_rtx,
							otherwise)));
      return to;
    };
  if (no == const0_rtx)
    zero_if (EQ, yes, operands[0]);
  else if (yes == const0_rtx)
    zero_if (NE, no, operands[0]);
  else
    {
      yes = zero_if (EQ, yes, gen_reg_rtx (word_mode));
      no = zero_if (NE, no, gen_reg_rtx (word_mode));
      emit_insn (isa_or (operands[0], yes, no));
    }
  return true;
}

/* What one instruction does costs one, however much it is: fused operations
   are why there are descriptions.  */

static int
isa_insn_cost (rtx_insn *insn, bool speed)
{
  if (recog_memoized (insn) < 0)
    return pattern_cost (PATTERN (insn), speed);
  switch (get_attr_type (insn))
    {
    case TYPE_MUL:
    case TYPE_DIV:
    case TYPE_FLOAT:
    case TYPE_FDIV:
    case TYPE_LOAD:
      return COSTS_N_INSNS (speed ? isa_time_of (insn).latency : 1);
    case TYPE_TWO:
      return COSTS_N_INSNS (2);
    case TYPE_MANY:
      return pattern_cost (PATTERN (insn), speed);
    default:
      return COSTS_N_INSNS (1);
    }
}

/* Calls.  An argument takes registers while there are some, and may go on on
   the stack; what is larger than two registers goes by its address.  */

/* In the hard ABI a floating-point number that a register holds goes in one for
   these, while there are some.  So do two, or one and an integer, that are all
   of a structure; and complex numbers.  */

struct isa_piece
{
  machine_mode mode;
  HOST_WIDE_INT offset;
};

static bool
isa_piece_number_p (machine_mode mode)
{
  return (ISA_HELD_MODE_P (mode)
	  && GET_MODE_SIZE (mode) <= (unsigned) ISA_NUMBER_BYTES);
}

/* Add what TYPE at OFFSET is made of to PIECES, of which there are COUNT.
   Return how many there are then; -1 if they are too many or of other kinds.  */

static int
isa_add_pieces (const_tree type, HOST_WIDE_INT offset, isa_piece *pieces,
		int count)
{
  machine_mode mode = TYPE_MODE (type);
  switch (TREE_CODE (type))
    {
    case RECORD_TYPE:
      if (!TYPE_SIZE (type) || TREE_CODE (TYPE_SIZE (type)) != INTEGER_CST)
	return -1;
      for (tree f = TYPE_FIELDS (type); f && count >= 0; f = DECL_CHAIN (f))
	if (TREE_CODE (f) == FIELD_DECL)
	  {
	    if (!TYPE_P (TREE_TYPE (f)))
	      return -1;
	    if (DECL_SIZE (f) && integer_zerop (DECL_SIZE (f)))
	      continue;
	    count = isa_add_pieces (TREE_TYPE (f),
				    offset + int_byte_position (f), pieces,
				    count);
	  }
      return count;

    case ARRAY_TYPE:
      {
	tree domain = TYPE_DOMAIN (type), size = TYPE_SIZE (type);
	if (!size || !tree_fits_uhwi_p (TYPE_SIZE_UNIT (type)) || !domain
	    || !TYPE_MAX_VALUE (domain)
	    || !tree_fits_uhwi_p (TYPE_MAX_VALUE (domain)))
	  return -1;
	HOST_WIDE_INT each = int_size_in_bytes (TREE_TYPE (type));
	HOST_WIDE_INT all = int_size_in_bytes (type);
	if (each <= 0)
	  return all == 0 ? count : -1;
	for (HOST_WIDE_INT at = 0; at < all && count >= 0; at += each)
	  count = isa_add_pieces (TREE_TYPE (type), offset + at, pieces, count);
	return count;
      }

    case COMPLEX_TYPE:
      mode = GET_MODE_INNER (mode);
      if (count || !SCALAR_FLOAT_MODE_P (mode) || !isa_piece_number_p (mode))
	return -1;
      pieces[0] = { mode, offset };
      pieces[1] = { mode, offset + (HOST_WIDE_INT) GET_MODE_SIZE (mode) };
      return 2;

    default:
      if (count == 2
	  || !(INTEGRAL_TYPE_P (type)
	       ? GET_MODE_SIZE (mode) <= UNITS_PER_WORD
	       : SCALAR_FLOAT_TYPE_P (type) && isa_piece_number_p (mode)))
	return -1;
      pieces[count] = { mode, offset };
      return count + 1;
    }
}

/* Make PIECES those of an argument or result of TYPE, or only a MODE, if it goes
   as said above, with WORDS and NUMBERS registers left.  Return how many there
   are, or 0.  */

static int
isa_pieces (const_tree type, machine_mode mode, int words, int numbers,
	    isa_piece *pieces)
{
  int count = 0;
  if (!isa_is_hard)
    return 0;
  if (type)
    count = isa_add_pieces (type, 0, pieces, 0);
  else if (isa_piece_number_p (mode))
    pieces[count++] = { mode, 0 };
  else if (GET_MODE_CLASS (mode) == MODE_COMPLEX_FLOAT
	   && isa_piece_number_p (GET_MODE_INNER (mode)))
    for (; count < 2; count++)
      pieces[count] = { GET_MODE_INNER (mode),
			count * (HOST_WIDE_INT) GET_MODE_UNIT_SIZE (mode) };
  int of_numbers = 0;
  for (int i = 0; i < count; i++)
    of_numbers += SCALAR_FLOAT_MODE_P (pieces[i].mode);
  return (count > 0 && of_numbers > 0 && of_numbers <= numbers
	  && count - of_numbers <= words) ? count : 0;
}

/* Where they are, from the registers WORD and NUMBER on, for a value of MODE.  */

static rtx
isa_pieces_rtx (const isa_piece *pieces, int count, machine_mode mode, int word,
		int number)
{
  rtx at[2];
  for (int i = 0; i < count; i++)
    at[i] = gen_rtx_REG (pieces[i].mode, SCALAR_FLOAT_MODE_P (pieces[i].mode)
					 ? number++ : word++);
  if (count == 1 && mode == pieces[0].mode)
    return at[0];
  rtvec all = rtvec_alloc (count);
  for (int i = 0; i < count; i++)
    RTVEC_ELT (all, i) = gen_rtx_EXPR_LIST (VOIDmode, at[i],
					    GEN_INT (pieces[i].offset));
  return gen_rtx_PARALLEL (mode, all);
}

/* The same for an argument, after those in CUM.  */

static int
isa_arg_pieces (cumulative_args_t cum, const function_arg_info &arg,
		isa_piece *pieces)
{
  if (!arg.named || arg.end_marker_p ())
    return 0;
  CUMULATIVE_ARGS none = { 0, 0 };
  const CUMULATIVE_ARGS *c = get_cumulative_args (cum);
  if (!c)
    c = &none;
  return isa_pieces (arg.type, arg.mode, ISA_ARGUMENTS - c->words,
		     ISA_HARD_ARGUMENTS - c->numbers, pieces);
}

static int
isa_words (const function_arg_info &arg)
{
  return CEIL (arg.promoted_size_in_bytes (), UNITS_PER_WORD);
}

static unsigned int
isa_function_arg_boundary (machine_mode mode, const_tree type)
{
  unsigned int align = type ? TYPE_ALIGN (AGGREGATE_TYPE_P (type)
					  ? type : TYPE_MAIN_VARIANT (type))
			    : GET_MODE_ALIGNMENT (mode);
  return MIN (STACK_BOUNDARY, MAX (PARM_BOUNDARY, align));
}

/* The first register for ARG.  Where va_arg reads, a pair starts at an even
   one.  */

static int
isa_first_word (cumulative_args_t cum, const function_arg_info &arg)
{
  int words = get_cumulative_args (cum)->words;
  if (!arg.named
      && isa_function_arg_boundary (arg.mode, arg.type) > BITS_PER_WORD)
    words = ROUND_UP (words, 2);
  return MIN (words, ISA_ARGUMENTS);
}

static rtx
isa_function_arg (cumulative_args_t cum, const function_arg_info &arg)
{
  if (arg.end_marker_p () || isa_words (arg) == 0)
    return NULL_RTX;
  isa_piece pieces[2];
  if (int count = isa_arg_pieces (cum, arg, pieces))
    return isa_pieces_rtx (pieces, count, arg.mode,
			   ISA_FIRST_ARGUMENT + get_cumulative_args (cum)->words,
			   ISA_FIRST_HARD_ARGUMENT
			   + get_cumulative_args (cum)->numbers);
  int first = isa_first_word (cum, arg);
  if (first == ISA_ARGUMENTS)
    return NULL_RTX;
  return gen_rtx_REG (arg.mode, ISA_FIRST_ARGUMENT + first);
}

static void
isa_function_arg_advance (cumulative_args_t cum, const function_arg_info &arg)
{
  isa_piece pieces[2];
  if (int count = isa_arg_pieces (cum, arg, pieces))
    {
      for (int i = 0; i < count; i++)
	if (SCALAR_FLOAT_MODE_P (pieces[i].mode))
	  get_cumulative_args (cum)->numbers++;
	else
	  get_cumulative_args (cum)->words++;
      return;
    }
  get_cumulative_args (cum)->words
    = MIN (isa_first_word (cum, arg) + isa_words (arg), ISA_ARGUMENTS);
}

static int
isa_arg_partial_bytes (cumulative_args_t cum, const function_arg_info &arg)
{
  isa_piece pieces[2];
  if (isa_arg_pieces (cum, arg, pieces))
    return 0;
  int left = ISA_ARGUMENTS - isa_first_word (cum, arg);
  return left && isa_words (arg) > left ? left * UNITS_PER_WORD : 0;
}

static bool
isa_pass_by_reference (cumulative_args_t cum, const function_arg_info &arg)
{
  isa_piece pieces[2];
  if (isa_arg_pieces (cum, arg, pieces))
    return false;
  return !IN_RANGE (arg.type_size_in_bytes (), 0, 2 * UNITS_PER_WORD);
}

static bool
isa_return_in_memory (const_tree type, const_tree)
{
  isa_piece pieces[2];
  if (isa_pieces (type, VOIDmode, 1, ISA_HARD_RESULTS, pieces))
    return false;
  return !IN_RANGE (int_size_in_bytes (type), 0, ISA_RESULTS * UNITS_PER_WORD);
}

static rtx
isa_function_value (const_tree type, const_tree function, bool)
{
  isa_piece pieces[2];
  if (int count = isa_pieces (type, VOIDmode, 1, ISA_HARD_RESULTS, pieces))
    return isa_pieces_rtx (pieces, count, TYPE_MODE (type), ISA_FIRST_RESULT,
			   ISA_FIRST_HARD_RESULT);
  int is_unsigned = TYPE_UNSIGNED (type);
  machine_mode mode
    = promote_function_mode (type, TYPE_MODE (type), &is_unsigned,
			     function, 1);
  return gen_rtx_REG (mode, ISA_FIRST_RESULT);
}

static rtx
isa_libcall_value (machine_mode mode, const_rtx)
{
  isa_piece pieces[2];
  if (int count = isa_pieces (NULL_TREE, mode, 1, ISA_HARD_RESULTS, pieces))
    return isa_pieces_rtx (pieces, count, mode, ISA_FIRST_RESULT,
			   ISA_FIRST_HARD_RESULT);
  return gen_rtx_REG (mode, ISA_FIRST_RESULT);
}

static bool
isa_function_value_regno_p (const unsigned int regno)
{
  return (regno == ISA_FIRST_RESULT
	  || (isa_is_hard && regno == ISA_FIRST_HARD_RESULT));
}

/* Save what is left of the registers just below the arguments on the stack:
   va_arg then sees one row of words.  */

static void
isa_setup_incoming_varargs (cumulative_args_t cum, const function_arg_info &arg,
			    int *, int no_rtl)
{
  CUMULATIVE_ARGS next = *get_cumulative_args (cum);
  if (!TYPE_NO_NAMED_ARGS_STDARG_P (TREE_TYPE (current_function_decl))
      || arg.type != NULL_TREE)
    isa_function_arg_advance (pack_cumulative_args (&next), arg);
  int left = ISA_ARGUMENTS - next.words;
  if (!no_rtl && left > 0)
    {
      rtx at = plus_constant (Pmode, virtual_incoming_args_rtx,
			      -left * UNITS_PER_WORD);
      rtx mem = gen_frame_mem (BLKmode, at);
      set_mem_alias_set (mem, get_varargs_alias_set ());
      move_block_from_reg (ISA_FIRST_ARGUMENT + next.words, mem, left);
    }
  cfun->machine->varargs_size = left * UNITS_PER_WORD;
}

static void
isa_va_start (tree valist, rtx next)
{
  next = plus_constant (Pmode, next, -cfun->machine->varargs_size);
  std_expand_builtin_va_start (valist, next);
}

/* Is X a function that a single jump calls?  Not a weak one, which may be
   missing: address 0 is far away.  */

bool
isa_near_function_p (const_rtx x)
{
  return (isa_short_calls && SYMBOL_REF_P (x) && !SYMBOL_REF_WEAK (x)
	  && (!flag_pic || SYMBOL_REF_LOCAL_P (x)));
}

/* A function whose call is more than one instruction.  */

bool
isa_far_function_p (const_rtx x)
{
  return SYMBOL_REF_P (x) && !isa_near_function_p (x);
}

/* The call of X, a function or a register, which is operand 0.  */

const char *
isa_call_text (const_rtx x)
{
  return (REG_P (x) ? ISA_TEXT_CALL_REGISTER
	  : isa_near_function_p (x) ? ISA_TEXT_CALL_NEAR : ISA_TEXT_CALL);
}

void
isa_expand_call (rtx result, rtx function, rtx size, bool is_last)
{
  rtx to = XEXP (function, 0);
  /* From another file: its address is in the global offset table, and nothing
     else is needed to find it.  */
  if (flag_pic && SYMBOL_REF_P (to) && !SYMBOL_REF_LOCAL_P (to))
    to = force_reg (Pmode, isa_load_symbol (to, NULL_RTX));
  if (is_last ? !isa_last_call_operand (to, Pmode) : !isa_call_operand (to, Pmode))
    to = force_reg (Pmode, to);
  rtx call = gen_rtx_CALL (VOIDmode, gen_rtx_MEM (SImode, to), size);
  if (result)
    call = gen_rtx_SET (result, call);
  if (is_last)
    {
      SIBLING_CALL_P (emit_call_insn (call)) = 1;
      return;
    }
  rtx link = gen_rtx_CLOBBER (VOIDmode, gen_rtx_REG (Pmode, ISA_RETURN_ADDRESS));
  emit_call_insn (gen_rtx_PARALLEL (VOIDmode, gen_rtvec (2, call, link)));
}

/* Handlers of interrupts: the kinds, and the instruction that ends each.  */

static const struct { const char *kind, *text; } isa_handler_returns[]
  = { ISA_HANDLER_RETURNS { NULL, NULL } };

static tree
isa_function_attribute (const char *name)
{
  return (current_function_decl
	  ? lookup_attribute (name,
			      TYPE_ATTRIBUTES (TREE_TYPE (current_function_decl)))
	  : NULL_TREE);
}

/* The number of KIND, a string or null for the first kind; -1: none.  */

static int
isa_handler_kind (const_tree kind)
{
  for (int i = 0; isa_handler_returns[i].kind; i++)
    if (!kind
	|| (TREE_CODE (kind) == STRING_CST
	    && !strcmp (TREE_STRING_POINTER (kind), isa_handler_returns[i].kind)))
      return i;
  return -1;
}

static bool
isa_handler_p (void)
{
  return isa_function_attribute ("interrupt") != NULL_TREE;
}

static bool
isa_naked_p (void)
{
  return isa_function_attribute ("naked") != NULL_TREE;
}

const char *
isa_return_text (void)
{
  tree interrupt = isa_function_attribute ("interrupt");
  if (!interrupt)
    return ISA_TEXT_RETURN;
  tree args = TREE_VALUE (interrupt);
  return isa_handler_returns[isa_handler_kind (args ? TREE_VALUE (args)
						    : NULL_TREE)].text;
}

/* __attribute__ ((interrupt)) and ((interrupt ("kind"))).  */

static tree
isa_handle_interrupt (tree *node, tree name, tree args, int, bool *no_add)
{
  *no_add = true;
  if (!isa_handler_returns[0].kind)
    error ("%qE functions need an instruction that returns from an interrupt, "
	   "and %qs has none", name, ISA_NAME);
  else if (isa_handler_kind (args ? TREE_VALUE (args) : NULL_TREE) < 0)
    error ("%qs has no such kind of %qE functions; one that it has is %qs",
	   ISA_NAME, name, isa_handler_returns[0].kind);
  else if (!VOID_TYPE_P (TREE_TYPE (*node)))
    error ("%qE functions cannot return a value", name);
  else if (TYPE_ARG_TYPES (*node)
	   && !VOID_TYPE_P (TREE_VALUE (TYPE_ARG_TYPES (*node))))
    error ("%qE functions cannot take arguments", name);
  else
    *no_add = false;
  return NULL_TREE;
}

TARGET_GNU_ATTRIBUTES (isa_attribute_table,
{
  /* { name, min_len, max_len, decl_req, type_req, fn_type_req,
       affects_type_identity, handler, exclude } */
  { "interrupt", 0, 1, false, true, true, false, isa_handle_interrupt, NULL },
  { "naked", 0, 0, false, true, true, false, NULL, NULL }
});

static bool
isa_warn_func_return (tree decl)
{
  return !lookup_attribute ("naked", TYPE_ATTRIBUTES (TREE_TYPE (decl)));
}

static bool
isa_allocate_stack_slots_for_args (void)
{
  return !isa_naked_p ();
}

/* In a handler, a register that is not saved cannot take the place of one that
   is.  */

bool
isa_hard_regno_rename_ok (unsigned int, unsigned int to)
{
  return !isa_handler_p () || df_regs_ever_live_p (to);
}

static bool
isa_hard_regno_scratch_ok (unsigned int regno)
{
  return !isa_handler_p () || df_regs_ever_live_p (regno);
}

/* Any function can be called last: calls.cc has seen that its arguments fit
   where ours were.  But a handler must return in its own way.  */

static bool
isa_function_ok_for_sibcall (tree, tree)
{
  return !isa_handler_p () && !isa_naked_p ();
}

/* What a handler interrupted uses every register: loading them again at its end
   is not in vain.  */

bool
isa_epilogue_uses (int)
{
  return epilogue_completed && isa_handler_p ();
}

/* A trampoline: code that finds its own address, and with it two words that
   follow, the static chain and the function.  */

#define ISA_TRAMPOLINE_WORDS (4 * ISA_BYTES)

static void
isa_asm_trampoline_template (FILE *file)
{
#ifdef ISA_TEXT_NEXT
  gcc_assert (ISA_TRAMPOLINE_WORDS % UNITS_PER_WORD == 0);
  rtx here = gen_rtx_REG (Pmode, ISA_TEMPORARY);
  rtx ops[] = { here, NULL_RTX };
  /* Its size is fixed.  */
  if (ISA_CODE_BYTES < ISA_BYTES)
    fputs ("\t.option\tpush\n\t.option\tnorvc\n", file);
  output_asm_insn (ISA_TEXT_NEXT, ops);
  for (int i = 0; i < 2; i++)
    {
      ops[0] = i ? here : gen_rtx_REG (Pmode, ISA_STATIC_CHAIN);
      ops[1] = gen_rtx_MEM (Pmode,
			    plus_constant (Pmode, here,
					   ISA_TRAMPOLINE_WORDS - ISA_BYTES
					   + i * UNITS_PER_WORD));
      output_asm_insn (ISA_TEXT_LOAD_WORD, ops);
    }
  output_asm_insn (ISA_TEXT_JUMP_REGISTER, &here);
  if (ISA_CODE_BYTES < ISA_BYTES)
    fputs ("\t.option\tpop\n", file);
  assemble_aligned_integer (UNITS_PER_WORD, const0_rtx);
  assemble_aligned_integer (UNITS_PER_WORD, const0_rtx);
#else
  (void) file;
  sorry ("no instruction gives the address of the next one to any register, "
	 "so nested functions have no address");
#endif
}

static void
isa_trampoline_init (rtx to, tree function, rtx chain)
{
  /* Word by word: small programs may have no memcpy.  */
  rtx code = assemble_trampoline_template ();
  for (int at = 0; at < ISA_TRAMPOLINE_WORDS; at += UNITS_PER_WORD)
    emit_move_insn (adjust_address (to, Pmode, at),
		    force_reg (Pmode, adjust_address (code, Pmode, at)));
  emit_move_insn (adjust_address (to, Pmode, ISA_TRAMPOLINE_WORDS), chain);
  emit_move_insn (adjust_address (to, Pmode,
				  ISA_TRAMPOLINE_WORDS + UNITS_PER_WORD),
		  XEXP (DECL_RTL (function), 0));
  rtx start = XEXP (to, 0);
  maybe_emit_call_builtin___clear_cache (start, plus_constant (Pmode, start,
							       TRAMPOLINE_SIZE));
}

static void
isa_conditional_register_usage (void)
{
  static const char kept[] = { ISA_HARD_KEPT 0 };
  for (int i = 0; i < ISA_NUMBERS; i++)
    if (isa_is_hard && kept[i])
      call_used_regs[ISA_FIRST_NUMBER + i] = 0;

  CLEAR_HARD_REG_SET (reg_class_contents[TAIL_REGS]);
  for (int i = 0; i < ISA_REGISTERS; i++)
    if (!fixed_regs[i] && call_used_regs[i] && i != ISA_RETURN_ADDRESS
	/* The end of a function may need it.  */
	&& i != ISA_TEMPORARY)
      SET_HARD_REG_BIT (reg_class_contents[TAIL_REGS], i);
}

/* A function that adds DELTA to the pointer to the object, and what is at
   VCALL_OFFSET of the object's table if that is not 0, and goes to FUNCTION:
   for a virtual function of several bases.  */

static void
isa_output_mi_thunk (FILE *file, tree thunk, HOST_WIDE_INT delta,
		     HOST_WIDE_INT vcall_offset, tree function)
{
  const char *name = IDENTIFIER_POINTER (DECL_ASSEMBLER_NAME (thunk));
  /* What has an argument is not free; ISA_TEMPORARY is not one.  */
  rtx number = gen_rtx_REG (Pmode, ISA_STATIC_CHAIN);
  rtx sum = gen_rtx_REG (Pmode, ISA_TEMPORARY);
  bool is_second = aggregate_value_p (TREE_TYPE (TREE_TYPE (function)),
				      function);
  rtx object = gen_rtx_REG (Pmode, ISA_FIRST_ARGUMENT + is_second);

  reload_completed = 1;
  epilogue_completed = 1;
  emit_note (NOTE_INSN_PROLOGUE_END);

  auto add = [&] (rtx to, rtx from, HOST_WIDE_INT value)
    {
      rtx by = GEN_INT (value);
      if (!satisfies_constraint_Q (by))
	{
	  emit_move_insn (number, by);
	  by = number;
	}
      emit_insn (isa_add (to, from, by));
    };
  if (delta)
    add (object, object, delta);
  if (vcall_offset)
    {
      emit_move_insn (sum, gen_rtx_MEM (Pmode, object));
      add (sum, sum, vcall_offset);
      emit_move_insn (sum, gen_rtx_MEM (Pmode, sum));
      emit_insn (isa_add (object, object, sum));
    }
  /* The register is in TAIL_REGS: it is not ISA_TEMPORARY.  */
  rtx to = XEXP (DECL_RTL (function), 0);
  emit_move_insn (number, to);
  rtx call = gen_rtx_CALL (VOIDmode, gen_rtx_MEM (SImode, number), const0_rtx);
  SIBLING_CALL_P (emit_call_insn (call)) = 1;

  rtx_insn *insn = get_insns ();
  shorten_branches (insn);
  assemble_start_function (thunk, name);
  final_start_function (insn, file, 1);
  final (insn, file, 1);
  final_end_function ();
  assemble_end_function (thunk, name);

  reload_completed = 0;
  epilogue_completed = 0;
}

static bool
isa_can_output_mi_thunk (const_tree, HOST_WIDE_INT, HOST_WIDE_INT, const_tree)
{
  return true;
}

/* The frame; isa.h has a picture.  */

struct isa_frame
{
  HOST_WIDE_INT locals;	/* with arguments for others: below what is saved */
  HOST_WIDE_INT saved;
  HOST_WIDE_INT above;	/* registers that held arguments */
  HOST_WIDE_INT total () const { return locals + saved + above; }
};

static HOST_WIDE_INT
isa_stack_align (HOST_WIDE_INT size)
{
  return ROUND_UP (size, STACK_BOUNDARY / BITS_PER_UNIT);
}

static bool
isa_eh_data_p (int regno)
{
  return (crtl->calls_eh_return
	  && IN_RANGE (regno, ISA_FIRST_ARGUMENT, ISA_FIRST_ARGUMENT + 3));
}

/* Does the end of the frame need a register to be made?  */

static bool
isa_large_locals_p (void)
{
  HOST_WIDE_INT size = (isa_stack_align (crtl->outgoing_args_size)
			+ isa_stack_align (get_frame_size ()));
  /* The rest is the saved registers.  */
  return (size + 2 * ISA_REGISTERS * UNITS_PER_WORD
	  + ISA_NUMBERS * ISA_NUMBER_BYTES > ISA_ADD_MAX);
}

/* How many words a handler saves that are in none of our registers: the flags
   of floating point, and those of a loop, which only others make here.  */

static int
isa_kept_words (void)
{
  if (!(ISA_HAVE_FLAGS || ISA_LOOP_STATE) || !isa_handler_p ())
    return 0;
  int all = ISA_HAVE_FLAGS + ISA_LOOP_STATE, count = 0;
  if (!crtl->is_leaf)
    return all;
  /* Not those of the start or the end, if it is just being made.  */
  push_topmost_sequence ();
  rtx_insn *first = get_insns ();
  pop_topmost_sequence ();
  for (rtx_insn *insn = first; insn; insn = NEXT_INSN (insn))
    if (!NONDEBUG_INSN_P (insn))
      continue;
    else if (extract_asm_operands (PATTERN (insn))
	     || GET_CODE (PATTERN (insn)) == ASM_INPUT)
      return all;
    else if (ISA_HAVE_FLAGS && recog_memoized (insn) >= 0
	     && (get_attr_type (insn) == TYPE_FLOAT
		 || get_attr_type (insn) == TYPE_FDIV))
      count = 1;
  return count;
}

static bool
isa_saved_p (int regno)
{
  if (isa_eh_data_p (regno))
    return true;
  if (regno == HARD_FRAME_POINTER_REGNUM && frame_pointer_needed)
    return true;
  if (regno == ISA_RETURN_ADDRESS)
    return (df_regs_ever_live_p (regno) || crtl->calls_eh_return
	    || (isa_handler_p () && !crtl->is_leaf));
  if (fixed_regs[regno] || regno >= ISA_REGISTERS + ISA_NUMBERS)
    return false;
  /* What a handler interrupts knows nothing of it.  */
  if (isa_handler_p ())
    return (df_regs_ever_live_p (regno)
	    || (!crtl->is_leaf && call_used_or_fixed_reg_p (regno))
	    || (regno == ISA_TEMPORARY
		&& (isa_large_locals_p () || isa_kept_words ())));
  return df_regs_ever_live_p (regno) && !call_used_or_fixed_reg_p (regno);
}

static isa_frame
isa_compute_frame (void)
{
  isa_frame f;
  f.locals = (isa_stack_align (crtl->outgoing_args_size)
	      + isa_stack_align (get_frame_size ()));
  int count = isa_kept_words (), numbers = 0;
  for (int regno = 0; regno < ISA_REGISTERS; regno++)
    count += isa_saved_p (regno);
  for (int i = 0; i < ISA_NUMBERS; i++)
    numbers += isa_saved_p (ISA_FIRST_NUMBER + i);
  f.saved = isa_stack_align (count * UNITS_PER_WORD);
  if (numbers)
    f.saved = isa_stack_align (ROUND_UP (count * UNITS_PER_WORD,
					 ISA_NUMBER_BYTES)
			       + numbers * ISA_NUMBER_BYTES);
  f.above = isa_stack_align (cfun->machine->varargs_size
			     + crtl->args.pretend_args_size);
  return f;
}

HOST_WIDE_INT
isa_initial_elimination_offset (int from, int to)
{
  isa_frame f = isa_compute_frame ();
  HOST_WIDE_INT offset = (from == FRAME_POINTER_REGNUM
			  ? f.locals
			  : f.total () - crtl->args.pretend_args_size);
  return to == STACK_POINTER_REGNUM ? offset : offset - f.locals - f.saved;
}

rtx
isa_return_addr (int count, rtx)
{
  return count ? const0_rtx : get_hard_reg_initial_val (Pmode, ISA_RETURN_ADDRESS);
}

/* It says which instruction set this is.  */

const char isa_name_macro[] = "__isa_" ISA_NAME;

/* How many registers setjmp keeps: what a function must, the stack pointer and
   the return address.  A C library takes the size of jmp_buf from it.  */

int
isa_saved_registers (void)
{
  static const char call_used[] = { ISA_CALL_USED };
  int count = 0;

  for (int i = 0; i < ISA_REGISTERS; i++)
    count += (!call_used[i] || i == ISA_STACK_POINTER
	      || i == ISA_RETURN_ADDRESS);
  if (!isa_is_hard)
    return count;
  /* Those for floating-point numbers follow, aligned.  */
  static const char kept[] = { ISA_HARD_KEPT 0 };
  int each = CEIL (ISA_NUMBER_BYTES, UNITS_PER_WORD);
  count = ROUND_UP (count, MAX (each, 1));
  for (int i = 0; i < ISA_NUMBERS; i++)
    count += kept[i] * each;
  return count;
}

/* Add BYTES to the stack pointer.  */

static void
isa_adjust_stack (HOST_WIDE_INT bytes, bool is_related)
{
  if (!bytes)
    return;
  rtx by = GEN_INT (bytes);
  if (!satisfies_constraint_Q (by))
    {
      by = gen_rtx_REG (Pmode, ISA_TEMPORARY);
      emit_move_insn (by, GEN_INT (bytes));
    }
  rtx_insn *insn
    = emit_insn (isa_add (stack_pointer_rtx, stack_pointer_rtx, by));
  if (is_related)
    {
      RTX_FRAME_RELATED_P (insn) = 1;
      add_reg_note (insn, REG_CFA_ADJUST_CFA,
		    gen_rtx_SET (stack_pointer_rtx,
				 plus_constant (Pmode, stack_pointer_rtx,
						bytes)));
    }
}

/* Save COUNT words of what isa_kept_words says at sp + TOP and below, or write
   them again.  */

static void
isa_move_kept (HOST_WIDE_INT top, int count, bool is_save)
{
  for (int i = 0; i < count; i++)
    {
      bool is_flags = ISA_HAVE_FLAGS && i == 0;
      machine_mode mode = is_flags ? SImode : Pmode;
      rtx number = GEN_INT (i - ISA_HAVE_FLAGS);
      rtx reg = gen_rtx_REG (mode, ISA_TEMPORARY);
      top -= UNITS_PER_WORD;
      rtx mem = gen_frame_mem (mode,
			       plus_constant (Pmode, stack_pointer_rtx, top));
      if (is_save)
	emit_insn (is_flags ? gen_isa_read_flags (reg)
		   : gen_isa_read_loop (reg, number));
      emit_move_insn (is_save ? mem : reg, is_save ? reg : mem);
      if (!is_save)
	emit_insn (is_flags ? gen_isa_write_flags (reg)
		   : gen_isa_write_loop (reg, number));
    }
}

/* Save the registers, or load them again; they end at sp + TOP, and CFA is the
   offset of our caller's stack pointer.  The return address is the last, where
   isa_expand_eh_return can find it.  Below them is what isa_kept_words
   counts, then the registers for numbers.  */

static void
isa_move_saved (HOST_WIDE_INT top, HOST_WIDE_INT cfa, bool is_save,
		bool with_eh_data)
{
  int kept = isa_kept_words ();
  if (!is_save && kept)
    {
      int count = 0;
      for (int regno = 0; regno < ISA_REGISTERS; regno++)
	count += isa_saved_p (regno);
      isa_move_kept (top - count * UNITS_PER_WORD, kept, false);
    }
  for (int i = -1; i < ISA_REGISTERS; i++)
    if (i != ISA_RETURN_ADDRESS
	&& isa_saved_p (i < 0 ? ISA_RETURN_ADDRESS : i))
      {
	int regno = i < 0 ? ISA_RETURN_ADDRESS : i;
	top -= UNITS_PER_WORD;
	if (isa_eh_data_p (regno) && !with_eh_data)
	  continue;
	rtx reg = gen_rtx_REG (Pmode, regno);
	rtx mem = gen_frame_mem (Pmode, plus_constant (Pmode, stack_pointer_rtx,
						       top));
	rtx_insn *insn = is_save ? emit_move_insn (mem, reg)
				 : emit_move_insn (reg, mem);
	RTX_FRAME_RELATED_P (insn) = 1;
	if (is_save)
	  continue;
	add_reg_note (insn, REG_CFA_RESTORE, reg);
	if (regno == HARD_FRAME_POINTER_REGNUM && frame_pointer_needed)
	  add_reg_note (insn, REG_CFA_DEF_CFA,
			plus_constant (Pmode, stack_pointer_rtx, cfa));
      }

  if (is_save)
    isa_move_kept (top, kept, true);
  top -= kept * UNITS_PER_WORD;
  top = ROUND_DOWN (top, MAX (ISA_NUMBER_BYTES, 1));
  machine_mode mode = ISA_NUMBER_BYTES == 8 ? DFmode : SFmode;
  for (int i = 0; i < ISA_NUMBERS; i++)
    if (isa_saved_p (ISA_FIRST_NUMBER + i))
      {
	top -= ISA_NUMBER_BYTES;
	rtx reg = gen_rtx_REG (mode, ISA_FIRST_NUMBER + i);
	rtx mem = gen_frame_mem (mode, plus_constant (Pmode, stack_pointer_rtx,
						      top));
	rtx_insn *insn = is_save ? emit_move_insn (mem, reg)
				 : emit_move_insn (reg, mem);
	RTX_FRAME_RELATED_P (insn) = 1;
	if (!is_save)
	  add_reg_note (insn, REG_CFA_RESTORE, reg);
      }
}

/* A frame that one instruction makes is made at once; else first the part with
   the saved registers, so that their offsets are small.  */

static HOST_WIDE_INT
isa_first_step (const isa_frame &f)
{
  bool is_small = (-f.total () >= ISA_ADD_MIN && f.total () <= ISA_ADD_MAX
		   && f.total () <= ISA_OFFSET_MAX);
  return is_small ? f.total () : f.saved + f.above;
}

void
isa_expand_prologue (void)
{
  /* The address of a handler goes into a register that may have no place for
     its lowest bits: with short instructions a function could start between
     whole ones.  */
  if ((isa_handler_p () || isa_naked_p ())
      && DECL_ALIGN (current_function_decl) < 32)
    SET_DECL_ALIGN (current_function_decl, 32);
  if (isa_naked_p ())
    return;
  isa_frame f = isa_compute_frame ();
  if (flag_stack_usage_info)
    current_function_static_stack_size = f.total ();
  HOST_WIDE_INT first = isa_first_step (f);
  isa_adjust_stack (-first, true);
  isa_move_saved (first - f.above, first, true, true);
  if (frame_pointer_needed)
    {
      rtx_insn *insn
	= emit_insn (isa_add (hard_frame_pointer_rtx, stack_pointer_rtx,
				 GEN_INT (first - f.above)));
      RTX_FRAME_RELATED_P (insn) = 1;
    }
  isa_adjust_stack (first - f.total (), !frame_pointer_needed);
  if (f.total () || frame_pointer_needed)
    emit_insn (gen_blockage ());
}

/* The notes about the frame are not only for a debugger: parts of two ends of
   a function may become one, and the frame must be the same in both.  */

void
isa_expand_epilogue (isa_end end)
{
  if (isa_naked_p ())
    {
      emit_jump_insn (gen_simple_return ());
      return;
    }
  bool is_eh_return = end == ISA_RETURNS_TO_HANDLER;
  isa_frame f = isa_compute_frame ();
  HOST_WIDE_INT first = isa_first_step (f);
  if (f.total () || frame_pointer_needed)
    emit_insn (gen_blockage ());
  if (cfun->calls_alloca)
    emit_insn (isa_add (stack_pointer_rtx, hard_frame_pointer_rtx,
			   GEN_INT (f.above - first)));
  else
    isa_adjust_stack (f.total () - first, !frame_pointer_needed);
  isa_move_saved (first - f.above, first, false, is_eh_return);
  if (f.total ())
    emit_insn (gen_blockage ());
  isa_adjust_stack (first, true);
  if (is_eh_return)
    emit_insn (isa_add (stack_pointer_rtx, stack_pointer_rtx,
			   EH_RETURN_STACKADJ_RTX));
  if (end == ISA_CALLS)
    {
      /* The function that is called returns with it.  */
      emit_use (gen_rtx_REG (Pmode, ISA_RETURN_ADDRESS));
      return;
    }
  if (isa_handler_p ())
    {
      emit_jump_insn (gen_simple_return ());
      return;
    }
  rtx back = gen_rtx_USE (VOIDmode, gen_rtx_REG (Pmode, ISA_RETURN_ADDRESS));
  emit_jump_insn (gen_rtx_PARALLEL (VOIDmode,
				    gen_rtvec (2, simple_return_rtx, back)));
}

/* Return to HANDLER, instead of to where this function was called.  */

void
isa_expand_eh_return (rtx handler)
{
  HOST_WIDE_INT above = isa_stack_align (cfun->machine->varargs_size);
  rtx mem = gen_frame_mem (Pmode, plus_constant (Pmode, arg_pointer_rtx,
						 -above - UNITS_PER_WORD));
  /* Nothing here seems to read it.  */
  MEM_VOLATILE_P (mem) = true;
  emit_move_insn (mem, handler);
}

bool
isa_can_use_return_p (void)
{
  return (reload_completed && !frame_pointer_needed && !isa_naked_p ()
	  && isa_compute_frame ().total () == 0);
}

/* Text.  */

/* The offset of a variable is its name; what is around that says the rest.  */

static bool
isa_output_addr_const_extra (FILE *file, rtx x)
{
  if (GET_CODE (x) != UNSPEC || !isa_thread_offset_p (x))
    return false;
  output_addr_const (file, XVECEXP (x, 0, 0));
  return true;
}

/* In data, for a debugger, nothing would.  */

static bool
isa_const_not_ok_for_debug_p (rtx x)
{
  return GET_CODE (x) == UNSPEC;
}

/* The symbol whose address isa_load_symbol makes.  */

static rtx
isa_delegitimize_address (rtx x)
{
  x = delegitimize_mem_from_attrs (x);
  rtx address = MEM_P (x) ? XEXP (x, 0) : x, more = NULL_RTX;
  if (GET_CODE (address) == PLUS && CONST_INT_P (XEXP (address, 1)))
    {
      more = XEXP (address, 1);
      address = XEXP (address, 0);
    }
  if (GET_CODE (address) != UNSPEC
      || (XINT (address, 1) != UNSPEC_LOCAL_ADDRESS
	  && XINT (address, 1) != UNSPEC_GLOBAL_ADDRESS))
    return x;
  address = XVECEXP (address, 0, 0);
  if (more)
    address = plus_constant (Pmode, address, INTVAL (more));
  return MEM_P (x) ? replace_equiv_address_nv (x, address) : address;
}

static void
isa_print_relocated (FILE *file, bool is_high, rtx x)
{
  bool is_thread = isa_mentions_tls_p (x);
  fprintf (file, "%%%s(",
	   is_high ? (is_thread ? ISA_RELOCATION_THREAD_HIGH
		      : ISA_RELOCATION_HIGH)
	   : is_thread ? ISA_RELOCATION_THREAD_LOW : ISA_RELOCATION_LOW);
  output_addr_const (file, x);
  fputc (')', file);
}

static void
isa_print_offset (FILE *file, machine_mode mode, rtx address)
{
  rtx base, offset;
  isa_split_address (mode, address, &base, &offset);
  if (GET_CODE (address) == LO_SUM)
    isa_print_relocated (file, false, offset);
  else
    output_addr_const (file, offset);
}

static void
isa_print_base (FILE *file, rtx address)
{
  rtx base, offset;
  isa_split_address (VOIDmode, address, &base, &offset);
  fputs (reg_names[REGNO (base)], file);
}

static void
isa_print_operand_address (FILE *file, machine_mode mode, rtx address)
{
  if (CONSTANT_P (address))
    {
      output_addr_const (file, address);
      return;
    }
  for (const char *c = ISA_ADDRESS; *c; c++)
    if (*c == 'O')
      isa_print_offset (file, mode, address);
    else if (*c == 'A')
      isa_print_base (file, address);
    else
      fputc (*c, file);
}

/* After %, for operand X:
   z  a register, or the one that reads as 0
   O  the offset of an address in memory
   A  its register
   h  the upper part of a symbol's address
   L  the rest of it
   U  a number, as the instruction for upper parts shows it
   B  which bit is the only one, or the only one that is not, in a number
   R  how far a rotation to the other side goes for the same  */

static void
isa_print_operand (FILE *file, rtx x, int code)
{
  switch (code)
    {
    case 'z':
      if (x == CONST0_RTX (GET_MODE (x)) && ISA_ZERO >= 0)
	{
	  fputs (reg_names[ISA_ZERO], file);
	  return;
	}
      break;
    case 'O':
    case 'A':
      if (!MEM_P (x))
	output_operand_lossage ("%%%c needs an operand in memory", code);
      else if (code == 'O')
	isa_print_offset (file, GET_MODE (x), XEXP (x, 0));
      else
	isa_print_base (file, XEXP (x, 0));
      return;
    case 'h':
      isa_print_relocated (file, true, x);
      return;
    case 'L':
      isa_print_relocated (file, false, x);
      return;
    case 'U':
      fprintf (file, HOST_WIDE_INT_PRINT_DEC,
	       (UINTVAL (x) & 0xffffffff) >> ISA_UPPER_SHIFT);
      return;
    case 'B':
      {
	unsigned HOST_WIDE_INT all = GET_MODE_MASK (word_mode);
	unsigned HOST_WIDE_INT bits = UINTVAL (x) & all;
	if (!pow2p_hwi (bits))
	  bits = ~bits & all;
	fprintf (file, "%d", exact_log2 (bits));
      }
      return;
    case 'R':
      fprintf (file, "%d", (int) (-UINTVAL (x) & (BITS_PER_WORD - 1)));
      return;
    case 'W':
      fprintf (file, "%d", (int) (-UINTVAL (x) & 31));
      return;
    case 0:
      break;
    default:
      output_operand_lossage ("invalid %%%c", code);
      return;
    }
  if (REG_P (x))
    fputs (reg_names[REGNO (x)], file);
  else if (MEM_P (x))
    output_address (GET_MODE (x), XEXP (x, 0));
  else if (CONST_DOUBLE_P (x) && x == CONST0_RTX (GET_MODE (x)))
    fputc ('0', file);
  else
    output_addr_const (file, x);
}

/* Atomic operations.  */

/* Compare and swap; OPERANDS are those of the pattern.  Less than a word is a
   part of one, of which the rest stays as it is.  */

void
isa_expand_compare_and_swap (rtx *operands)
{
  rtx memory = operands[2];
  machine_mode mode = GET_MODE (memory);
  rtx old = gen_reg_rtx (SImode), expected, equal;

#if ISA_WIDE
  if (mode == DImode)
    {
      old = gen_reg_rtx (DImode);
      expected = force_reg (DImode, operands[3]);
      emit_insn (gen_isa_swap_if_word (old, memory, expected,
				       force_reg (DImode, operands[4])));
      emit_move_insn (operands[1], old);
      equal = old;
    }
  else
#endif
  if (mode == SImode)
    {
      expected = force_reg (SImode, operands[3]);
      emit_insn (gen_isa_swap_if (old, memory,
				  force_reg (word_mode, isa_whole (expected)),
				  force_reg (SImode, operands[4])));
      emit_move_insn (operands[1], old);
      equal = old;
    }
  else
    {
      auto two = [] (rtx_code code, rtx a, rtx b)
      {
	return expand_simple_binop (SImode, code, a, b, NULL_RTX, 1,
				    OPTAB_WIDEN);
      };
      rtx address = force_reg (Pmode, XEXP (memory, 0));
      rtx word
	= gen_rtx_MEM (SImode, expand_simple_binop (Pmode, AND, address,
						    GEN_INT (-4), NULL_RTX, 1,
						    OPTAB_DIRECT));
      address = gen_lowpart (SImode, address);
      rtx shift = two (ASHIFT, two (AND, address, GEN_INT (3)), GEN_INT (3));
      rtx ones = force_reg (SImode, GEN_INT (GET_MODE_MASK (mode)));
      rtx mask = two (ASHIFT, ones, shift);
      auto place = [&] (rtx value)
      {
	value = convert_modes (SImode, mode, force_reg (mode, value), 1);
	return force_reg (SImode, two (ASHIFT, value, shift));
      };

      MEM_VOLATILE_P (word) = 1;
      set_mem_alias_set (word, ALIAS_SET_MEMORY_BARRIER);
      expected = place (operands[3]);
      emit_insn (gen_isa_swap_if_part (old, word,
				       force_reg (word_mode,
						  isa_whole (expected)),
				       place (operands[4]),
				       force_reg (word_mode, isa_whole (mask)),
				       expand_simple_unop (SImode, NOT, mask,
							   NULL_RTX, 1)));
      emit_move_insn (operands[1],
		      gen_lowpart (mode, two (LSHIFTRT, old, shift)));
      equal = two (AND, old, mask);
    }
  rtx same = emit_store_flag_force (operands[0], EQ, equal, expected,
				    GET_MODE (equal), 1, 1);
  if (same != operands[0])
    emit_move_insn (operands[0], same);
}

/* Registers.  */

static bool
isa_modes_tieable_p (machine_mode a, machine_mode b)
{
  return a == b || (!ISA_HELD_MODE_P (a) && !ISA_HELD_MODE_P (b));
}

/* Registers for floating-point numbers hold one, of one format.  */

static bool
isa_can_change_mode_class (machine_mode from, machine_mode to, reg_class_t c)
{
  return from == to || !reg_classes_intersect_p (NUMBER_REGS, c);
}

static unsigned int
isa_hard_regno_nregs (unsigned int regno, machine_mode mode)
{
  return (ISA_NUMBER_REGNO_P (regno)
	  ? 1 : CEIL (GET_MODE_SIZE (mode), UNITS_PER_WORD));
}

/* No instruction moves the bits of larger numbers.  */

static bool
isa_secondary_memory_needed (machine_mode mode, reg_class_t a, reg_class_t b)
{
  return (GET_MODE_SIZE (mode) > UNITS_PER_WORD
	  && (a == NUMBER_REGS) != (b == NUMBER_REGS));
}

static int
isa_register_move_cost (machine_mode mode, reg_class_t a, reg_class_t b)
{
  int words = CEIL (GET_MODE_SIZE (mode), UNITS_PER_WORD);
  if (a == NUMBER_REGS && b == NUMBER_REGS)
    return 2;
  if (reg_classes_intersect_p (NUMBER_REGS, a)
      || reg_classes_intersect_p (NUMBER_REGS, b))
    return words > 1 ? 12 : 4;
  return 2 * words;
}

/* Constants other than zero come from memory, or through an integer.  */

static reg_class_t
isa_preferred_reload_class (rtx x, reg_class_t c)
{
  return CONST_DOUBLE_P (x) && c == NUMBER_REGS ? NO_REGS : c;
}

/* _Float16 is there for all, with functions if there are no instructions.  */

static bool
isa_scalar_mode_supported_p (scalar_mode mode)
{
  return mode == HFmode || default_scalar_mode_supported_p (mode);
}

static bool
isa_libgcc_floating_mode_supported_p (scalar_float_mode mode)
{
  return (mode == HFmode
	  || default_libgcc_floating_mode_supported_p (mode));
}

/* There are only functions that convert it: the rest is done with 32 bits, which
   has all its values.  */

static void
isa_init_libfuncs (void)
{
  static const optab optabs[]
    = {add_optab, sub_optab, smul_optab, sdiv_optab, neg_optab, eq_optab,
       ne_optab, lt_optab, le_optab, gt_optab, ge_optab, unord_optab};
  for (optab o : optabs)
    set_optab_libfunc (o, HFmode, NULL);
}

static enum flt_eval_method
isa_excess_precision (enum excess_precision_type type)
{
  switch (type)
    {
    case EXCESS_PRECISION_TYPE_FAST:
    case EXCESS_PRECISION_TYPE_STANDARD:
      return (ISA_HAVE_HF ? FLT_EVAL_METHOD_PROMOTE_TO_FLOAT16
	      : FLT_EVAL_METHOD_PROMOTE_TO_FLOAT);
    case EXCESS_PRECISION_TYPE_IMPLICIT:
    case EXCESS_PRECISION_TYPE_FLOAT16:
      return FLT_EVAL_METHOD_PROMOTE_TO_FLOAT16;
    default:
      gcc_unreachable ();
    }
}

/* Loops that the processor counts, one at a time.  */

static bool
isa_can_use_doloop_p (const widest_int &, const widest_int &,
		      unsigned int depth, bool entered_at_top)
{
  /* What a handler interrupts may be in such a loop.  */
  return ISA_HAVE_LOOP && isa_loops && depth == 1 && entered_at_top
	 && !isa_handler_p () && !isa_naked_p ();
}

/* Whether the ends of loops that are still there become branches.  */
bool isa_loops_are_made;

void
isa_split_loop_end (rtx *operands)
{
  rtx count = operands[0];
  if (MEM_P (count))
    {
      count = operands[2];
      emit_move_insn (count, operands[0]);
    }
  emit_insn (isa_add (count, count, constm1_rtx));
  if (count != operands[0])
    emit_move_insn (operands[0], count);
  rtx test = gen_rtx_NE (VOIDmode, count, const0_rtx);
  emit_jump_insn (isa_cbranch (test, count, const0_rtx, operands[1]));
}

static rtx
isa_loop_count (rtx_insn *insn)
{
  if (!JUMP_P (insn) || recog_memoized (insn) != CODE_FOR_isa_loop_end)
    return NULL_RTX;
  rtx count = SET_DEST (XVECEXP (PATTERN (insn), 0, 1));
  return REG_P (count) ? count : NULL_RTX;
}

static void
isa_loop_fail (hwloop_info loop)
{
  try_split (PATTERN (loop->loop_end), loop->loop_end, 1);
}

/* Not more, and not a jump, which may become more.  Of an asm nobody knows.  */

static bool
isa_is_one_instruction (rtx_insn *insn)
{
  return NONJUMP_INSN_P (insn) && recog_memoized (insn) >= 0
	 && get_attr_length (insn) == ISA_BYTES
	 && get_attr_type (insn) != TYPE_TWO
	 && get_attr_type (insn) != TYPE_MANY;
}

static bool
isa_make_loop (hwloop_info loop)
{
  if (loop->depth > 1 || loop->has_call || loop->iter_reg_used
      || loop->iter_reg_used_outside || loop->incoming_dest != loop->head)
    return false;

  /* It begins after the instruction that makes it, so nothing else may come
     here from before.  */
  edge e;
  edge_iterator ei;
  unsigned ix;
  FOR_EACH_EDGE (e, ei, loop->head->preds)
    if ((e->flags & EDGE_COMPLEX)
	|| ((e->flags & EDGE_FALLTHRU)
	    && bitmap_bit_p (loop->block_bitmap, e->src->index)))
      return false;

  /* Its end is in reach, with what may be added.  */
  int length = 4 * ISA_BYTES;
  rtx_insn *insn = loop->start_label;
  for (; insn && insn != loop->loop_end; insn = NEXT_INSN (insn))
    if (NONDEBUG_INSN_P (insn))
      length += get_attr_length (insn);
  if (!insn || length > ISA_LOOP_BYTES)
    return false;

  /* It ends with one instruction that always runs.  Before a jump to its end,
     which is that, there is none.  */
  rtx_insn *last = PREV_INSN (loop->loop_end);
  while (last != BB_HEAD (loop->tail) && !NONDEBUG_INSN_P (last))
    last = PREV_INSN (last);
  if (!isa_is_one_instruction (last))
    last = emit_insn_before (gen_nop (), loop->loop_end);
  rtx_code_label *end = gen_label_rtx ();
  emit_label_before (end, last);
  LABEL_NUSES (end)++;

  start_sequence ();
  emit_label (gen_label_rtx ());
  rtx_insn *make = emit_insn (gen_isa_loop (loop->iter_reg, end));
  rtx_insn *seq = end_sequence ();
  emit_insn_before (seq, BB_HEAD (loop->head));
  basic_block bb = create_basic_block (seq, make, loop->head->prev_bb);
  FOR_EACH_VEC_SAFE_ELT (loop->incoming, ix, e)
    if (e->flags & EDGE_FALLTHRU)
      redirect_edge_succ (e, bb);
    else
      redirect_edge_and_branch_force (e, bb);
  make_edge (bb, loop->head, EDGE_FALLTHRU);
  delete_insn (loop->loop_end);
  return true;
}

static void
isa_reorg (void)
{
  if (!ISA_HAVE_LOOP || !optimize)
    return;
  static hw_doloop_hooks hooks = {isa_loop_count, isa_make_loop, isa_loop_fail};
  compute_bb_for_insn ();
  isa_loops_are_made = true;
  reorg_loops (true, &hooks);
  for (rtx_insn *insn = get_insns (), *next; insn; insn = next)
    {
      next = NEXT_INSN (insn);
      if (isa_loop_count (insn))
	try_split (PATTERN (insn), insn, 1);
    }
  isa_loops_are_made = false;
  df_finish_pass (false);
}

/* The two that are gone in the end hold addresses only.  */

static bool
isa_hard_regno_mode_ok (unsigned int regno, machine_mode mode)
{
  if (ISA_NUMBER_REGNO_P (regno))
    return (ISA_HELD_MODE_P (mode)
	    && GET_MODE_SIZE (mode) <= ISA_NUMBER_BYTES);
  if (regno >= ISA_REGISTERS)
    return mode == Pmode;
  return regno + hard_regno_nregs (regno, mode) <= ISA_REGISTERS;
}

static unsigned char
isa_class_max_nregs (reg_class_t c, machine_mode mode)
{
  if (c == NUMBER_REGS)
    return 1;
  return CEIL (GET_MODE_SIZE (mode), UNITS_PER_WORD);
}

/* long double has 128 bits, as in the ABI of RISC-V.  */

static machine_mode
isa_c_mode_for_floating_type (enum tree_index ti)
{
  return ti == TI_LONG_DOUBLE_TYPE ? TFmode : default_mode_for_floating_type (ti);
}

#undef TARGET_OPTION_OVERRIDE
#define TARGET_OPTION_OVERRIDE isa_option_override
#undef TARGET_LEGITIMATE_CONSTANT_P
#define TARGET_LEGITIMATE_CONSTANT_P isa_legitimate_constant_p
#undef TARGET_DELEGITIMIZE_ADDRESS
#define TARGET_DELEGITIMIZE_ADDRESS isa_delegitimize_address
#undef TARGET_HAVE_TLS
#define TARGET_HAVE_TLS (ISA_THREAD_POINTER >= 0)
#undef TARGET_ASM_OUTPUT_ADDR_CONST_EXTRA
#define TARGET_ASM_OUTPUT_ADDR_CONST_EXTRA isa_output_addr_const_extra
#undef TARGET_CONST_NOT_OK_FOR_DEBUG_P
#define TARGET_CONST_NOT_OK_FOR_DEBUG_P isa_const_not_ok_for_debug_p
#undef TARGET_CANNOT_FORCE_CONST_MEM
#define TARGET_CANNOT_FORCE_CONST_MEM isa_cannot_force_const_mem
#undef TARGET_LEGITIMATE_ADDRESS_P
#define TARGET_LEGITIMATE_ADDRESS_P isa_legitimate_address_p
#undef TARGET_LEGITIMIZE_ADDRESS
#define TARGET_LEGITIMIZE_ADDRESS isa_legitimize_address
#undef TARGET_LEGITIMIZE_ADDRESS_DISPLACEMENT
#define TARGET_LEGITIMIZE_ADDRESS_DISPLACEMENT \
  isa_legitimize_address_displacement
#undef TARGET_RTX_COSTS
#define TARGET_RTX_COSTS isa_rtx_costs
/* Variables near each other, by the address of one: at offsets of a load, and
   with room for those within a variable.  */
#undef TARGET_MIN_ANCHOR_OFFSET
#define TARGET_MIN_ANCHOR_OFFSET (ISA_OFFSET_MIN / 2)
#undef TARGET_MAX_ANCHOR_OFFSET
#define TARGET_MAX_ANCHOR_OFFSET (ISA_OFFSET_MAX / 2)
#undef TARGET_SCHED_ADJUST_COST
#define TARGET_SCHED_ADJUST_COST isa_sched_adjust_cost
#undef TARGET_INSN_COST
#define TARGET_INSN_COST isa_insn_cost
#undef TARGET_ADDRESS_COST
#define TARGET_ADDRESS_COST hook_int_rtx_mode_as_bool_0
#undef TARGET_FUNCTION_ARG
#define TARGET_FUNCTION_ARG isa_function_arg
#undef TARGET_FUNCTION_ARG_ADVANCE
#define TARGET_FUNCTION_ARG_ADVANCE isa_function_arg_advance
#undef TARGET_FUNCTION_ARG_BOUNDARY
#define TARGET_FUNCTION_ARG_BOUNDARY isa_function_arg_boundary
#undef TARGET_ARG_PARTIAL_BYTES
#define TARGET_ARG_PARTIAL_BYTES isa_arg_partial_bytes
#undef TARGET_PASS_BY_REFERENCE
#define TARGET_PASS_BY_REFERENCE isa_pass_by_reference
#undef TARGET_RETURN_IN_MEMORY
#define TARGET_RETURN_IN_MEMORY isa_return_in_memory
#undef TARGET_FUNCTION_VALUE
#define TARGET_FUNCTION_VALUE isa_function_value
#undef TARGET_LIBCALL_VALUE
#define TARGET_LIBCALL_VALUE isa_libcall_value
#undef TARGET_FUNCTION_VALUE_REGNO_P
#define TARGET_FUNCTION_VALUE_REGNO_P isa_function_value_regno_p
#undef TARGET_PROMOTE_FUNCTION_MODE
#define TARGET_PROMOTE_FUNCTION_MODE default_promote_function_mode_always_promote
#undef TARGET_SETUP_INCOMING_VARARGS
#define TARGET_SETUP_INCOMING_VARARGS isa_setup_incoming_varargs
#undef TARGET_EXPAND_BUILTIN_VA_START
#define TARGET_EXPAND_BUILTIN_VA_START isa_va_start
#undef TARGET_STRICT_ARGUMENT_NAMING
#define TARGET_STRICT_ARGUMENT_NAMING hook_bool_CUMULATIVE_ARGS_true
#undef TARGET_PRINT_OPERAND
#define TARGET_PRINT_OPERAND isa_print_operand
#undef TARGET_PRINT_OPERAND_ADDRESS
#define TARGET_PRINT_OPERAND_ADDRESS isa_print_operand_address
#undef TARGET_VECTOR_MODE_SUPPORTED_P
#define TARGET_VECTOR_MODE_SUPPORTED_P isa_vector_mode_supported_p
#undef TARGET_VECTORIZE_PREFERRED_SIMD_MODE
#define TARGET_VECTORIZE_PREFERRED_SIMD_MODE isa_preferred_simd_mode
#undef TARGET_MODES_TIEABLE_P
#define TARGET_MODES_TIEABLE_P isa_modes_tieable_p
#undef TARGET_HARD_REGNO_MODE_OK
#define TARGET_HARD_REGNO_MODE_OK isa_hard_regno_mode_ok
#undef TARGET_HARD_REGNO_NREGS
#define TARGET_HARD_REGNO_NREGS isa_hard_regno_nregs
#undef TARGET_CAN_CHANGE_MODE_CLASS
#define TARGET_CAN_CHANGE_MODE_CLASS isa_can_change_mode_class
#undef TARGET_SECONDARY_MEMORY_NEEDED
#define TARGET_SECONDARY_MEMORY_NEEDED isa_secondary_memory_needed
#undef TARGET_REGISTER_MOVE_COST
#define TARGET_REGISTER_MOVE_COST isa_register_move_cost
#undef TARGET_PREFERRED_RELOAD_CLASS
#define TARGET_PREFERRED_RELOAD_CLASS isa_preferred_reload_class
#undef TARGET_INIT_LIBFUNCS
#define TARGET_INIT_LIBFUNCS isa_init_libfuncs
#undef TARGET_SCALAR_MODE_SUPPORTED_P
#define TARGET_SCALAR_MODE_SUPPORTED_P isa_scalar_mode_supported_p
#undef TARGET_LIBGCC_FLOATING_MODE_SUPPORTED_P
#define TARGET_LIBGCC_FLOATING_MODE_SUPPORTED_P \
  isa_libgcc_floating_mode_supported_p
#undef TARGET_C_EXCESS_PRECISION
#define TARGET_C_EXCESS_PRECISION isa_excess_precision
#undef TARGET_CLASS_MAX_NREGS
#define TARGET_CLASS_MAX_NREGS isa_class_max_nregs
#undef TARGET_C_MODE_FOR_FLOATING_TYPE
#define TARGET_C_MODE_FOR_FLOATING_TYPE isa_c_mode_for_floating_type
#undef TARGET_CONSTANT_ALIGNMENT
#define TARGET_CONSTANT_ALIGNMENT constant_alignment_word_strings
#undef TARGET_FUNCTION_OK_FOR_SIBCALL
#define TARGET_FUNCTION_OK_FOR_SIBCALL isa_function_ok_for_sibcall
#undef TARGET_ATTRIBUTE_TABLE
#define TARGET_ATTRIBUTE_TABLE isa_attribute_table
#undef TARGET_WARN_FUNC_RETURN
#define TARGET_WARN_FUNC_RETURN isa_warn_func_return
#undef TARGET_ALLOCATE_STACK_SLOTS_FOR_ARGS
#define TARGET_ALLOCATE_STACK_SLOTS_FOR_ARGS isa_allocate_stack_slots_for_args
#undef TARGET_HARD_REGNO_SCRATCH_OK
#define TARGET_HARD_REGNO_SCRATCH_OK isa_hard_regno_scratch_ok
#undef TARGET_ASM_TRAMPOLINE_TEMPLATE
#define TARGET_ASM_TRAMPOLINE_TEMPLATE isa_asm_trampoline_template
#undef TARGET_TRAMPOLINE_INIT
#define TARGET_TRAMPOLINE_INIT isa_trampoline_init
#undef TARGET_CONDITIONAL_REGISTER_USAGE
#define TARGET_CONDITIONAL_REGISTER_USAGE isa_conditional_register_usage
#undef TARGET_ASM_OUTPUT_MI_THUNK
#define TARGET_ASM_OUTPUT_MI_THUNK isa_output_mi_thunk
#undef TARGET_ASM_CAN_OUTPUT_MI_THUNK
#define TARGET_ASM_CAN_OUTPUT_MI_THUNK isa_can_output_mi_thunk
#undef TARGET_ASM_ALIGNED_HI_OP
#define TARGET_ASM_ALIGNED_HI_OP "\t.2byte\t"
#undef TARGET_ASM_ALIGNED_SI_OP
#define TARGET_ASM_ALIGNED_SI_OP "\t.4byte\t"
#undef TARGET_ASM_ALIGNED_DI_OP
#define TARGET_ASM_ALIGNED_DI_OP "\t.8byte\t"

#undef TARGET_CAN_USE_DOLOOP_P
#define TARGET_CAN_USE_DOLOOP_P isa_can_use_doloop_p
#undef TARGET_MACHINE_DEPENDENT_REORG
#define TARGET_MACHINE_DEPENDENT_REORG isa_reorg

struct gcc_target targetm = TARGET_INITIALIZER;
