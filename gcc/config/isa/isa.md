;; What every instruction set has, with the texts of isa-set.h.
;; Copyright (C) 2026 The authors of the HLS project.
;;
;; This file is part of a modified GCC.
;;
;; GCC is free software; you can redistribute it and/or modify it
;; under the terms of the GNU General Public License as published
;; by the Free Software Foundation; either version 3, or (at your
;; option) any later version.
;;
;; GCC is distributed in the hope that it will be useful, but WITHOUT
;; ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
;; or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
;; License for more details.
;;
;; You should have received a copy of the GNU General Public License
;; along with GCC; see the file COPYING3.  If not see
;; <http://www.gnu.org/licenses/>.

(define_c_enum "unspecv" [UNSPECV_BLOCKAGE UNSPECV_SET_THREAD
			  UNSPECV_BARRIER
			  UNSPECV_SWAP_IF
			  UNSPECV_INSTRUCTIONS UNSPECV_LOOP
			  UNSPECV_READ_FLAGS UNSPECV_WRITE_FLAGS
			  UNSPECV_READ_LOOP UNSPECV_WRITE_LOOP])
;; In isa-insns.md there are more of these.

;; Of a thread-local variable: how far it is from the thread pointer.
(define_c_enum "unspec" [UNSPEC_THREAD_OFFSET UNSPEC_BOX
			 UNSPEC_LOCAL_ADDRESS UNSPEC_GLOBAL_ADDRESS
			 UNSPEC_LOAD_THREAD_OFFSET UNSPEC_THREAD_PLACE
			 UNSPEC_LOOP_END])

(include "predicates.md")
(include "constraints.md")

;; Of what the scheduler waits for, in cycles.
(define_constants [(LONGEST 63)])

;; In bytes.
(define_attr "length" "" (const_int LENGTH))
(define_attr "type" "alu,mul,div,load,store,atomic,branch,call,two,many,
   float,fdiv"
  (const_string "alu"))
;; Which instruction of the set it is, from 1; 0 if that is for its type to say.
(define_attr "instruction" "" (const_int 0))
;; One is issued per cycle.  How long they take isa_sched_adjust_cost says, as it
;; depends on -mtune.
(define_automaton "isa")
(define_cpu_unit "isa_core" "isa")
(define_insn_reservation "isa_any" 1 (eq_attr "type" "!div,fdiv") "isa_core")
;; As long as the scheduler can wait for anything: its queue depends on it.
(define_insn_reservation "isa_long" LONGEST (eq_attr "type" "div,fdiv")
  "isa_core")
(define_asm_attributes
  [(set (attr "length") (const_int LENGTH_ASM)) (set_attr "type" "many")])

(define_mode_iterator SHORT [QI HI])
;; X, in isa-insns.md, is the mode of a register and an address.  With registers of
;; 64 bits there are operations of 32 too, whose results have the sign above.
(define_mode_iterator GPR [SI (DI "ISA_WIDE")])
(define_mode_iterator WHOLE [QI HI SI (DI "ISA_WIDE")])
(define_mode_iterator MOVE [QI HI SI (DI "ISA_WIDE") HF SF
			    (DF "ISA_WIDE || ISA_OWN_MODE_P (DFmode)")
			    (V4QI "ISA_PACKED_8 && !ISA_WIDE")
			    (V2HI "ISA_PACKED_16 && !ISA_WIDE")
			    (V8QI "ISA_PACKED_8 && ISA_WIDE")
			    (V4HI "ISA_PACKED_16 && ISA_WIDE")
			    (V2SI "ISA_PACKED_32 && ISA_WIDE")
			    (V1SI "ISA_PACKED_SUM")])
(define_mode_attr bits [(QI "8") (HI "16") (SI "32") (DI "64")
			(HF "16") (SF "32") (DF "64")
			(V4QI "32") (V2HI "32") (V1SI "32")
			(V8QI "64") (V4HI "64") (V2SI "64")])
;; Several numbers in a register.
(define_mode_iterator VEC [(V4QI "ISA_PACKED_8 && !ISA_WIDE")
			   (V2HI "ISA_PACKED_16 && !ISA_WIDE")
			   (V8QI "ISA_PACKED_8 && ISA_WIDE")
			   (V4HI "ISA_PACKED_16 && ISA_WIDE")
			   (V2SI "ISA_PACKED_32 && ISA_WIDE")
			   (V1SI "ISA_PACKED_SUM")])
(define_mode_attr element [(V4QI "QI") (V2HI "HI")
			   (V8QI "QI") (V4HI "HI") (V2SI "SI") (V1SI "SI")])
(define_mode_attr of [(V4QI "qi") (V2HI "hi") (V8QI "qi") (V4HI "hi")
		      (V2SI "si") (V1SI "si")])
;; Floating-point numbers, and those of which the bits fit an integer.
(define_mode_iterator NUMBER [HF SF DF])
(define_mode_iterator SMALL [HF SF (DF "ISA_WIDE")])
(define_code_iterator any_extend [sign_extend zero_extend])
(define_code_attr extend [(sign_extend "extend") (zero_extend "zero_extend")])
(define_code_attr SU [(sign_extend "S") (zero_extend "U")])
(define_code_iterator any_extract [sign_extract zero_extract])
(define_code_attr extract [(sign_extract "extract") (zero_extract "extractu")])
(define_code_attr shift [(sign_extract "ashiftrt") (zero_extract "lshiftrt")])
(define_code_attr is_unsigned [(sign_extend "false") (zero_extend "true")
			       (sign_extract "false") (zero_extract "true")])

;; Moves.

(define_expand "mov<mode>"
  [(set (match_operand:MOVE 0 "nonimmediate_operand")
	(match_operand:MOVE 1 "general_operand"))]
  ""
{
  isa_expand_move (<MODE>mode, operands[0], operands[1]);
  DONE;
})

(define_insn "*mov<mode>"
  [(set (match_operand:MOVE 0 "nonimmediate_operand" "=r,r,r,r,r,m")
	(match_operand:MOVE 1 "isa_move_operand"     " r,Z,I,U,m,rZ"))]
  "!ISA_HELD_MODE_P (<MODE>mode)
   && GET_MODE_SIZE (<MODE>mode) <= UNITS_PER_WORD
   && (register_operand (operands[0], <MODE>mode)
       || reg_or_0_operand (operands[1], <MODE>mode))"
{
  switch (which_alternative)
    {
    case 0:
      return ISA_TEXT_MOVE;
    case 1:
      operands[1] = const0_rtx;
      return ISA_TEXT_SMALL;
    case 2:
      return ISA_TEXT_SMALL;
    case 3:
      return ISA_TEXT_UPPER;
    case 4:
      return isa_access (operands[1], ISA_LOAD_TEXT_<bits>,
			 ISA_LOAD_MOVES_<bits>);
    default:
      return isa_access (operands[0], ISA_TEXT_STORE<bits>,
			 ISA_TEXT_STORE<bits>_MOVES);
    }
}
  [(set_attr "type" "alu,alu,alu,alu,load,store")])

;; A number of several instructions, in one piece while instructions are combined:
;; most masks are then a part of what uses them.
(define_insn_and_split "*long_number"
  [(set (match_operand:DI 0 "register_operand" "=r")
	(match_operand:DI 1 "const_int_operand" "n"))]
  "ISA_WIDE && !isa_move_operand (operands[1], DImode)"
  "#"
  "&& 1"
  [(const_int 0)]
{
  isa_expand_move (DImode, operands[0], operands[1]);
  DONE;
}
  [(set_attr "type" "two")])

;; Floating-point numbers that have registers of their own.

(define_insn "*mov<mode>_number"
  [(set (match_operand:SMALL 0 "nonimmediate_operand" "=f,f,m,f, *r,*r, *r,*m")
	(match_operand:SMALL 1 "isa_move_operand"     " f,m,f,rZ,f, *rZ,*m,*rZ"))]
  "ISA_OWN_MODE_P (<MODE>mode)
   && (register_operand (operands[0], <MODE>mode)
       || reg_or_0_operand (operands[1], <MODE>mode))"
{
  switch (which_alternative)
    {
    case 0:
      return ISA_TEXT_MOVE_NUMBER;
    case 1:
      return ISA_TEXT_LOAD_<MODE>;
    case 2:
      return ISA_TEXT_STORE_<MODE>;
    case 3:
      return ISA_TEXT_FROM_BITS_<MODE>;
    case 4:
      return ISA_TEXT_TO_BITS_<MODE>;
    case 5:
      if (REG_P (operands[1]))
	return ISA_TEXT_MOVE;
      operands[1] = const0_rtx;
      return ISA_TEXT_SMALL;
    case 6:
      return ISA_LOAD_TEXT_<bits>;
    default:
      return ISA_TEXT_STORE<bits>;
    }
}
  [(set_attr "type" "alu,load,store,alu,alu,alu,load,store")])

;; Numbers of 16 bits without instructions for them: only between functions are
;; they in these registers, with ones above.
(define_insn "*movhf_held"
  [(set (match_operand:HF 0 "nonimmediate_operand" "=r, r,m, f,r,f")
	(match_operand:HF 1 "isa_move_operand"     " rZ,m,rZ,f,f,r"))]
  "ISA_HELD_MODE_P (HFmode) && !ISA_OWN_MODE_P (HFmode)
   && (register_operand (operands[0], HFmode)
       || reg_or_0_operand (operands[1], HFmode))"
{
  switch (which_alternative)
    {
    case 0:
      if (REG_P (operands[1]))
	return ISA_TEXT_MOVE;
      operands[1] = const0_rtx;
      return ISA_TEXT_SMALL;
    case 1:
      return ISA_LOAD_TEXT_16;
    case 2:
      return ISA_TEXT_STORE16;
    case 3:
      return ISA_TEXT_MOVE_NUMBER;
    case 4:
      return ISA_TEXT_TO_BITS_SF;
    default:
      return ISA_TEXT_FROM_BITS_SF;
    }
}
  [(set_attr "type" "alu,load,store,alu,alu,alu")])

(define_insn "isa_box"
  [(set (match_operand:HF 0 "register_operand" "=f")
	(unspec:HF [(match_operand:SI 1 "register_operand" "r")] UNSPEC_BOX))]
  "ISA_HELD_MODE_P (HFmode)"
{ return ISA_TEXT_FROM_BITS_SF; })

;; Of two words, unless registers for integers hold it.
(define_insn_and_split "*movdf_number"
  [(set (match_operand:DF 0 "nonimmediate_operand" "=f,f,m,*r, *r,*m")
	(match_operand:DF 1 "isa_move_operand"     " f,m,f,*rZ,*m,*rZ"))]
  "ISA_OWN_MODE_P (DFmode) && !ISA_WIDE
   && (register_operand (operands[0], DFmode)
       || reg_or_0_operand (operands[1], DFmode))"
{
  switch (which_alternative)
    {
    case 0:
      return ISA_TEXT_MOVE_NUMBER;
    case 1:
      return ISA_TEXT_LOAD_DF;
    case 2:
      return ISA_TEXT_STORE_DF;
    default:
      return "#";
    }
}
  "&& reload_completed && isa_split_pair_p (operands)"
  [(set (match_dup 2) (match_dup 3))
   (set (match_dup 4) (match_dup 5))]
{ isa_split_pair (operands); }
  [(set_attr "type" "alu,load,store,two,two,two")
   (set (attr "length") (if_then_else (eq_attr "type" "two")
				      (const_int LENGTH_TWO)
				      (const_int LENGTH)))])

;; Comparisons are of three kinds; others are made from them.
(define_expand "cstore<NUMBER:mode>4"
  [(set (match_operand:X 0 "register_operand")
	(match_operator:X 1 "comparison_operator"
	  [(match_operand:NUMBER 2 "register_operand")
	   (match_operand:NUMBER 3 "register_operand")]))]
  "ISA_COMPARE_MODE_P (<NUMBER:MODE>mode)"
{
  isa_expand_number_cstore (operands);
  DONE;
})

(define_expand "cbranch<mode>4"
  [(set (pc)
	(if_then_else (match_operator 0 "comparison_operator"
			[(match_operand:NUMBER 1 "register_operand")
			 (match_operand:NUMBER 2 "register_operand")])
		      (label_ref (match_operand 3 ""))
		      (pc)))]
  "ISA_COMPARE_MODE_P (<MODE>mode)"
{
  isa_expand_number_cbranch (operands);
  DONE;
})

;; What handlers of interrupts keep.
(define_insn "isa_read_flags"
  [(set (match_operand:SI 0 "register_operand" "=r")
	(unspec_volatile:SI [(const_int 0)] UNSPECV_READ_FLAGS))]
  "ISA_HAVE_FLAGS"
{ return ISA_TEXT_READ_FLAGS; })

(define_insn "isa_write_flags"
  [(unspec_volatile [(match_operand:SI 0 "register_operand" "r")]
		    UNSPECV_WRITE_FLAGS)]
  "ISA_HAVE_FLAGS"
{ return ISA_TEXT_WRITE_FLAGS; })

;; The registers of a loop, by their number.
(define_insn "isa_read_loop"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec_volatile:X [(match_operand 1 "const_int_operand" "")]
			   UNSPECV_READ_LOOP))]
  "ISA_LOOP_STATE"
{
  static const char *const texts[]
    = { ISA_TEXT_READ_LOOP_0, ISA_TEXT_READ_LOOP_1, ISA_TEXT_READ_LOOP_2 };
  return texts[INTVAL (operands[1])];
})

(define_insn "isa_write_loop"
  [(unspec_volatile [(match_operand:X 0 "register_operand" "r")
		     (match_operand 1 "const_int_operand" "")]
		    UNSPECV_WRITE_LOOP)]
  "ISA_LOOP_STATE"
{
  static const char *const texts[]
    = { ISA_TEXT_WRITE_LOOP_0, ISA_TEXT_WRITE_LOOP_1, ISA_TEXT_WRITE_LOOP_2 };
  return texts[INTVAL (operands[1])];
})

;; An address: the upper part of it, then the rest, which may instead be the
;; offset of a load or store.  Not of what goes by distance: register allocation
;; tries this for the constants that it puts in memory.
(define_insn "*high"
  [(set (match_operand:X 0 "register_operand" "=r")
	(high:X (match_operand:X 1 "isa_symbolic_operand" "i")))]
  "!ISA_BY_DISTANCE || isa_thread_offset_p (operands[1])"
{ return ISA_TEXT_HIGH; })

(define_insn "*low"
  [(set (match_operand:X 0 "register_operand" "=r")
	(lo_sum:X (match_operand:X 1 "register_operand" "r")
		   (match_operand:X 2 "isa_symbolic_operand" "i")))]
  ""
{ return ISA_TEXT_LOW; })

;; The thread pointer, for __builtin_thread_pointer and its like.  Nothing seems
;; to read a new one, so its setting is volatile.
(define_expand "get_thread_pointer<x>"
  [(set (match_operand:X 0 "register_operand")
	(match_dup 1))]
  "ISA_THREAD_POINTER >= 0"
{ operands[1] = isa_thread_pointer (); })

(define_expand "set_thread_pointer<x>"
  [(set (match_dup 1)
	(unspec_volatile:X [(match_operand:X 0 "register_operand")]
			    UNSPECV_SET_THREAD))]
  "ISA_THREAD_POINTER >= 0"
{ operands[1] = isa_thread_pointer (); })

(define_insn "*set_thread_pointer"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec_volatile:X [(match_operand:X 1 "register_operand" "r")]
			    UNSPECV_SET_THREAD))]
  ""
{ return ISA_TEXT_MOVE; })

;; Extension.  Of a register, if an instruction does it, in isa-insns.md.

(define_expand "<extend><SHORT:mode><GPR:mode>2"
  [(set (match_operand:GPR 0 "register_operand")
	(any_extend:GPR (match_operand:SHORT 1 "nonimmediate_operand")))]
  ""
{
  if (!ISA_HAVE_<SU><SHORT:bits>)
    operands[1] = force_reg (<SHORT:MODE>mode, operands[1]);
})

;; Otherwise by shifts, but as one until registers are known: so it can still
;; become a part of an instruction that does more.  A split looks only at what an
;; insn is like, so ask whether it was not an instruction of isa-insns.md.
(define_insn_and_split "*shifts_<extend><SHORT:mode><GPR:mode>"
  [(set (match_operand:GPR 0 "register_operand" "=r")
	(any_extend:GPR (match_operand:SHORT 1 "register_operand" "r")))]
  ""
  "#"
  "&& reload_completed
   && isa_two_p (insn)"
  [(const_int 0)]
{
  isa_split_extend (operands[0], operands[1], <is_unsigned>);
  DONE;
}
  [(set_attr "type" "two") (set (attr "length") (const_int LENGTH_TWO))])

;; Of an int to a register of 64 bits.
(define_expand "<extend>sidi2"
  [(set (match_operand:DI 0 "register_operand")
	(any_extend:DI (match_operand:SI 1 "nonimmediate_operand")))]
  "ISA_WIDE"
{
  if (!ISA_HAVE_<SU>32)
    operands[1] = force_reg (SImode, operands[1]);
})

(define_insn "*sign_word"
  [(set (match_operand:DI 0 "register_operand" "=r,r")
	(sign_extend:DI (match_operand:SI 1 "nonimmediate_operand" "r,m")))]
  "ISA_WIDE && (ISA_HAVE_S32 || register_operand (operands[1], SImode))"
  "@
   * return ISA_TEXT_SIGN_WORD;
   * return isa_access (operands[1], ISA_TEXT_LOAD_S32, ISA_TEXT_LOAD_S32_MOVES);"
  [(set_attr "type" "alu,load")])

(define_insn_and_split "*shifts_zero_word"
  [(set (match_operand:DI 0 "register_operand" "=r")
	(zero_extend:DI (match_operand:SI 1 "register_operand" "r")))]
  "ISA_WIDE"
  "#"
  "&& reload_completed && isa_two_p (insn)"
  [(const_int 0)]
{
  isa_split_extend (operands[0], operands[1], true);
  DONE;
}
  [(set_attr "type" "two") (set (attr "length") (const_int LENGTH_TWO))])

;; An index without a sign, times the size of what it is for.
(define_insn_and_split "*shifts_zero_word_up"
  [(set (match_operand:DI 0 "register_operand" "=r")
	(and:DI (ashift:DI (match_operand:DI 1 "register_operand" "r")
			   (match_operand:SI 2 "const_int_operand" "n"))
		(match_operand:DI 3 "const_int_operand" "n")))]
  "ISA_WIDE && IN_RANGE (INTVAL (operands[2]), 1, 31)
   && UINTVAL (operands[3]) == HOST_WIDE_INT_UC (0xffffffff)
			       << INTVAL (operands[2])"
  "#"
  "&& reload_completed && isa_two_p (insn)"
  [(set (match_dup 0) (ashift:DI (match_dup 1) (const_int 32)))
   (set (match_dup 0) (lshiftrt:DI (match_dup 0) (match_dup 2)))]
{ operands[2] = GEN_INT (32 - INTVAL (operands[2])); }
  [(set_attr "type" "two") (set (attr "length") (const_int LENGTH_TWO))])

;; The top of the low 32 bits.
(define_insn "*top_of_word"
  [(set (match_operand:DI 0 "register_operand" "=r")
	(zero_extract:DI (match_operand:DI 1 "register_operand" "r")
			 (match_operand 2 "const_int_operand" "n")
			 (match_operand 3 "const_int_operand" "n")))]
  "ISA_WIDE && INTVAL (operands[3]) > 0
   && INTVAL (operands[2]) + INTVAL (operands[3]) == 32"
{
  operands[2] = operands[3];
  return ISA_TEXT_SHIFT_RIGHT_WORD;
})

;; The same for a part of a register, unless a number can mask it.
(define_insn_and_split "*shifts_<extract>"
  [(set (match_operand:X 0 "register_operand" "=r")
	(any_extract:X (match_operand:X 1 "register_operand" "r")
			(match_operand 2 "const_int_operand" "n")
			(match_operand 3 "const_int_operand" "n")))]
  "INTVAL (operands[2]) > 0 && INTVAL (operands[3]) > 0
   && INTVAL (operands[2]) + INTVAL (operands[3]) < BITS_PER_WORD
   && (!<is_unsigned>
       || (HOST_WIDE_INT_1U << INTVAL (operands[2])) - 1 > ISA_SMALL_MAX)"
  "#"
  "&& reload_completed && isa_two_p (insn)"
  [(set (match_dup 0) (ashift:X (match_dup 1) (match_dup 2)))
   (set (match_dup 0) (<shift>:X (match_dup 0) (match_dup 3)))]
{
  int width = INTVAL (operands[2]);
  operands[2] = GEN_INT (BITS_PER_WORD - width - INTVAL (operands[3]));
  operands[3] = GEN_INT (BITS_PER_WORD - width);
}
  [(set_attr "type" "two") (set (attr "length") (const_int LENGTH_TWO))])

(define_insn "*load_<extend><SHORT:mode><GPR:mode>"
  [(set (match_operand:GPR 0 "register_operand" "=r")
	(any_extend:GPR (match_operand:SHORT 1 "memory_operand" "m")))]
  "ISA_HAVE_<SU><SHORT:bits>"
{
  return isa_access (operands[1], ISA_TEXT_LOAD_<SU><SHORT:bits>,
		     ISA_TEXT_LOAD_<SU><SHORT:bits>_MOVES);
}
  [(set_attr "type" "load")])

(define_insn "*load_zero_word"
  [(set (match_operand:DI 0 "register_operand" "=r")
	(zero_extend:DI (match_operand:SI 1 "memory_operand" "m")))]
  "ISA_WIDE && ISA_HAVE_U32"
{
  return isa_access (operands[1], ISA_TEXT_LOAD_U32,
		     ISA_TEXT_LOAD_U32_MOVES);
}
  [(set_attr "type" "load")])

;; Several numbers in a register: what there is besides the instructions, which are
;; in isa-insns.md.

(define_code_iterator any_logic [and ior xor])
(define_code_attr logic [(and "and") (ior "ior") (xor "xor")])

(define_expand "<logic><mode>3"
  [(set (match_operand:VEC 0 "register_operand")
	(any_logic:VEC (match_operand:VEC 1 "register_operand")
		       (match_operand:VEC 2 "register_operand")))]
  ""
{
  isa_expand_whole (<CODE>, operands[0], operands[1], operands[2]);
  DONE;
})

(define_expand "one_cmpl<mode>2"
  [(set (match_operand:VEC 0 "register_operand")
	(not:VEC (match_operand:VEC 1 "register_operand")))]
  ""
{
  isa_expand_whole (XOR, operands[0], operands[1], constm1_rtx);
  DONE;
})

(define_expand "neg<mode>2"
  [(set (match_operand:VEC 0 "register_operand")
	(minus:VEC (match_dup 2) (match_operand:VEC 1 "register_operand")))]
  ""
{
  operands[2] = CONST0_RTX (<MODE>mode);
  if (!reg_or_0_operand (operands[2], <MODE>mode))
    operands[2] = force_reg (<MODE>mode, operands[2]);
})

;; The vectoriser makes sums of products in this mode.
(define_expand "addv1si3"
  [(set (match_operand:V1SI 0 "register_operand")
	(plus:V1SI (match_operand:V1SI 1 "register_operand")
		   (match_operand:V1SI 2 "register_operand")))]
  "ISA_PACKED_SUM"
{
  isa_expand_whole (PLUS, operands[0], operands[1], operands[2]);
  DONE;
})

;; Towards the first number.
(define_expand "vec_shr_<mode>"
  [(match_operand:VEC 0 "register_operand")
   (match_operand:VEC 1 "register_operand")
   (match_operand:SI 2 "const_int_operand")]
  ""
{
  isa_expand_whole (LSHIFTRT, operands[0], operands[1], operands[2]);
  DONE;
})

(define_expand "vec_init<mode><of>"
  [(match_operand:VEC 0 "register_operand")
   (match_operand 1 "")]
  ""
{
  isa_expand_vector (operands[0], operands[1]);
  DONE;
})

(define_expand "vec_duplicate<mode>"
  [(match_operand:VEC 0 "register_operand")
   (match_operand:<element> 1 "general_operand")]
  ""
{
  isa_expand_same (operands[0], operands[1]);
  DONE;
})

(define_expand "vec_extract<mode><of>"
  [(match_operand:<element> 0 "register_operand")
   (match_operand:VEC 1 "register_operand")
   (match_operand:SI 2 "const_int_operand")]
  ""
{
  rtx whole = gen_lowpart (word_mode, operands[1]);
  int by = INTVAL (operands[2]) * GET_MODE_BITSIZE (<element>mode);
  if (by)
    whole = expand_simple_binop (word_mode, LSHIFTRT, whole, GEN_INT (by),
				 NULL_RTX, 1, OPTAB_DIRECT);
  emit_move_insn (operands[0], gen_lowpart (<element>mode, whole));
  DONE;
})

(define_expand "vec_cmp<mode><mode>"
  [(set (match_operand:VEC 0 "register_operand")
	(match_operator:VEC 1 "comparison_operator"
	  [(match_operand:VEC 2 "register_operand")
	   (match_operand:VEC 3 "register_operand")]))]
  "ISA_COMPARES_MODE_P (<MODE>mode)"
{
  isa_expand_mask (operands[0], GET_CODE (operands[1]), operands[2],
		   operands[3]);
  DONE;
})

(define_expand "vec_cmpu<mode><mode>"
  [(set (match_operand:VEC 0 "register_operand")
	(match_operator:VEC 1 "comparison_operator"
	  [(match_operand:VEC 2 "register_operand")
	   (match_operand:VEC 3 "register_operand")]))]
  "ISA_COMPARES_MODE_P (<MODE>mode)"
{
  isa_expand_mask (operands[0], GET_CODE (operands[1]), operands[2],
		   operands[3]);
  DONE;
})

;; The numbers of the first where the mask has ones, else those of the second.
(define_expand "vcond_mask_<mode><mode>"
  [(match_operand:VEC 0 "register_operand")
   (match_operand:VEC 1 "general_operand")
   (match_operand:VEC 2 "general_operand")
   (match_operand:VEC 3 "register_operand")]
  ""
{
  isa_expand_masked (operands);
  DONE;
})

;; Comparisons and branches, of whole registers: what is shorter has its sign
;; above, which is as good for a comparison without signs.

(define_expand "cstore<GPR:mode>4"
  [(set (match_operand:X 0 "register_operand")
	(match_operator:X 1 "ordered_comparison_operator"
	  [(match_operand:GPR 2 "register_operand")
	   (match_operand:GPR 3 "nonmemory_operand")]))]
  ""
{
  if (isa_expand_cstore (operands))
    DONE;
  FAIL;
})

(define_expand "cbranch<mode>4"
  [(set (pc)
	(if_then_else (match_operator 0 "ordered_comparison_operator"
			[(match_operand:GPR 1 "register_operand")
			 (match_operand:GPR 2 "nonmemory_operand")])
		      (label_ref (match_operand 3 ""))
		      (pc)))]
  ""
{ isa_expand_cbranch (operands); })

;; One that does not reach goes around a jump.
(define_insn "*branch"
  [(set (pc)
	(if_then_else (match_operator 0 "isa_branch_operator"
			[(match_operand:X 1 "reg_or_0_operand" "rZ")
			 (match_operand:X 2 "reg_or_0_operand" "rZ")])
		      (label_ref (match_operand 3 "" ""))
		      (pc)))]
  ""
{ return isa_output_branch (insn, operands); }
  [(set_attr "type" "branch")
   (set (attr "length")
	(if_then_else
	  (and (match_operand 0 "isa_direct_branch_operator" "")
	       (and (ge (minus (match_dup 3) (pc)) (const_int BRANCH_LOW))
		    (le (minus (match_dup 3) (pc)) (const_int BRANCH_HIGH))))
	  (const_int LENGTH)
	  (const_int LENGTH_AROUND)))])

(define_insn "jump"
  [(set (pc) (label_ref (match_operand 0 "" "")))]
  ""
{ return ISA_TEXT_JUMP; }
  [(set_attr "type" "branch")])

(define_insn "indirect_jump"
  [(set (pc) (match_operand:X 0 "register_operand" "r"))]
  ""
{ return ISA_TEXT_JUMP_REGISTER; }
  [(set_attr "type" "branch")])

(define_expand "tablejump"
  [(parallel [(set (pc) (match_operand:SI 0 "register_operand"))
	      (use (label_ref (match_operand 1 "")))])]
  ""
{
  operands[0] = convert_modes (Pmode, SImode, operands[0], 0);
  if (CASE_VECTOR_PC_RELATIVE)
    {
      rtx table = gen_reg_rtx (Pmode), to = gen_reg_rtx (Pmode);
      emit_insn (gen_isa_local_address (table,
					gen_rtx_LABEL_REF (Pmode, operands[1])));
      emit_insn (isa_add (to, table, operands[0]));
      operands[0] = to;
    }
  emit_jump_insn (gen_isa_tablejump (operands[0], operands[1]));
  DONE;
})

(define_insn "isa_tablejump"
  [(set (pc) (match_operand:X 0 "register_operand" "r"))
   (use (label_ref (match_operand 1 "" "")))]
  ""
{ return ISA_TEXT_JUMP_REGISTER; }
  [(set_attr "type" "branch")])

;; Addresses for code that runs at any address: of a symbol in the same file, of
;; one that may be elsewhere, how far a thread-local variable is from the
;; thread pointer, and what __tls_get_addr takes for one.  The last three are in the
;; global offset table.
(define_insn "isa_local_address"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec:X [(match_operand:X 1 "" "")] UNSPEC_LOCAL_ADDRESS))]
  "ISA_HAVE_PIC"
{ return ISA_TEXT_LOCAL_ADDRESS; }
  [(set_attr "type" "two")
   (set (attr "length") (const_int LENGTH_LOCAL_ADDRESS))])

(define_insn "isa_global_address"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec:X [(match_operand:X 1 "" "")] UNSPEC_GLOBAL_ADDRESS))]
  "ISA_HAVE_PIC"
{ return ISA_TEXT_GLOBAL_ADDRESS; }
  [(set_attr "type" "load")
   (set (attr "length") (const_int LENGTH_GLOBAL_ADDRESS))])

(define_insn "isa_thread_offset"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec:X [(match_operand:X 1 "" "")] UNSPEC_LOAD_THREAD_OFFSET))]
  "ISA_HAVE_THREAD_OFFSET"
{ return ISA_TEXT_THREAD_OFFSET; }
  [(set_attr "type" "load")
   (set (attr "length") (const_int LENGTH_THREAD_OFFSET))])

(define_insn "isa_thread_place"
  [(set (match_operand:X 0 "register_operand" "=r")
	(unspec:X [(match_operand:X 1 "" "")] UNSPEC_THREAD_PLACE))]
  "ISA_HAVE_THREAD_PLACE"
{ return ISA_TEXT_THREAD_PLACE; }
  [(set_attr "type" "two")
   (set (attr "length") (const_int LENGTH_THREAD_PLACE))])

;; Calls.

(define_expand "call"
  [(call (match_operand 0 "") (match_operand 1 ""))]
  ""
{
  isa_expand_call (NULL_RTX, operands[0], operands[1], false);
  DONE;
})

(define_expand "call_value"
  [(set (match_operand 0 "")
	(call (match_operand 1 "") (match_operand 2 "")))]
  ""
{
  isa_expand_call (operands[0], operands[1], operands[2], false);
  DONE;
})

;; The last call of a function, which then returns to our caller: a jump.
(define_expand "sibcall"
  [(call (match_operand 0 "") (match_operand 1 ""))]
  ""
{
  isa_expand_call (NULL_RTX, operands[0], operands[1], true);
  DONE;
})

(define_expand "sibcall_value"
  [(set (match_operand 0 "")
	(call (match_operand 1 "") (match_operand 2 "")))]
  ""
{
  isa_expand_call (operands[0], operands[1], operands[2], true);
  DONE;
})

(define_insn "*sibcall"
  [(call (mem:SI (match_operand:X 0 "isa_last_call_operand" "S,j"))
	 (match_operand 1 "" ""))]
  "SIBLING_CALL_P (insn)"
{ return which_alternative == 0 ? ISA_TEXT_JUMP_NEAR : ISA_TEXT_JUMP_REGISTER; }
  [(set_attr "type" "call")])

(define_insn "*sibcall_value"
  [(set (match_operand 0 "" "")
	(call (mem:SI (match_operand:X 1 "isa_last_call_operand" "S,j"))
	      (match_operand 2 "" "")))]
  "SIBLING_CALL_P (insn)"
{
  operands[0] = operands[1];
  return which_alternative == 0 ? ISA_TEXT_JUMP_NEAR : ISA_TEXT_JUMP_REGISTER;
}
  [(set_attr "type" "call")])

(define_insn "*call"
  [(call (mem:SI (match_operand:X 0 "isa_call_operand" "S,r"))
	 (match_operand 1 "" ""))
   (clobber (reg:X RA_REGNUM))]
  "!SIBLING_CALL_P (insn)"
{ return isa_call_text (operands[0]); }
  [(set_attr "type" "call")
   (set (attr "length") (if_then_else (match_test "isa_far_function_p (operands[0])")
				      (const_int LENGTH_CALL)
				      (const_int LENGTH)))])

(define_insn "*call_value"
  [(set (match_operand 0 "" "")
	(call (mem:SI (match_operand:X 1 "isa_call_operand" "S,r"))
	      (match_operand 2 "" "")))
   (clobber (reg:X RA_REGNUM))]
  "!SIBLING_CALL_P (insn)"
{
  operands[0] = operands[1];
  return isa_call_text (operands[0]);
}
  [(set_attr "type" "call")
   (set (attr "length") (if_then_else (match_test "isa_far_function_p (operands[1])")
				      (const_int LENGTH_CALL)
				      (const_int LENGTH)))])

(define_expand "prologue"
  [(const_int 0)]
  ""
{
  isa_expand_prologue ();
  DONE;
})

(define_expand "epilogue"
  [(const_int 0)]
  ""
{
  isa_expand_epilogue (ISA_RETURNS);
  DONE;
})

(define_expand "sibcall_epilogue"
  [(const_int 0)]
  ""
{
  isa_expand_epilogue (ISA_CALLS);
  DONE;
})

(define_insn "return"
  [(return)]
  "isa_can_use_return_p ()"
{ return isa_return_text (); }
  [(set_attr "type" "branch")
   (set (attr "length") (const_int LENGTH_RETURN))])

(define_insn "simple_return"
  [(simple_return)]
  ""
{ return isa_return_text (); }
  [(set_attr "type" "branch")
   (set (attr "length") (const_int LENGTH_RETURN))])

(define_insn "*return_to"
  [(simple_return)
   (use (reg:X RA_REGNUM))]
  ""
{ return isa_return_text (); }
  [(set_attr "type" "branch")
   (set (attr "length") (const_int LENGTH_RETURN))])

;; To the handler of an exception; the frame goes when it is known.
(define_expand "eh_return"
  [(use (match_operand 0 "general_operand"))]
  ""
{
  isa_expand_eh_return (operands[0]);
  emit_jump_insn (gen_eh_return_internal ());
  emit_barrier ();
  DONE;
})

(define_insn_and_split "eh_return_internal"
  [(eh_return)]
  ""
  "#"
  "epilogue_completed"
  [(const_int 0)]
{
  isa_expand_epilogue (ISA_RETURNS_TO_HANDLER);
  DONE;
})

;; Nothing moves across it.
(define_insn "blockage"
  [(unspec_volatile [(const_int 0)] UNSPECV_BLOCKAGE)]
  ""
  ""
  [(set_attr "length" "0")])

;; Loops that the processor counts.  The end of one stays a jump until
;; isa_reorg, which makes the loop with an instruction before it; if that cannot
;; be, or the count had to go to memory, this is a subtraction and a branch.
(define_expand "doloop_end"
  [(parallel
     [(set (pc) (if_then_else (ne (match_operand 0 "" "") (const_int 1))
			      (label_ref (match_operand 1 "" ""))
			      (pc)))
      (set (match_dup 0) (plus:X (match_dup 0) (const_int -1)))
      (unspec [(const_int 0)] UNSPEC_LOOP_END)
      (clobber (match_dup 2))])]
  "ISA_HAVE_LOOP"
{
  if (GET_MODE (operands[0]) != Pmode)
    FAIL;
  operands[2] = gen_rtx_SCRATCH (Pmode);
})

(define_insn "isa_loop_end"
  [(set (pc) (if_then_else (ne (match_operand:X 0 "nonimmediate_operand" "+r,m")
			       (const_int 1))
			   (label_ref (match_operand 1 "" ""))
			   (pc)))
   (set (match_dup 0) (plus:X (match_dup 0) (const_int -1)))
   (unspec [(const_int 0)] UNSPEC_LOOP_END)
   (clobber (match_scratch:X 2 "=X,&r"))]
  "ISA_HAVE_LOOP"
  "#"
  [(set_attr "type" "many")
   (set (attr "length") (const_int LENGTH_LOOP_END))])

(define_split
  [(set (pc) (if_then_else (ne (match_operand:X 0 "nonimmediate_operand")
			       (const_int 1))
			   (label_ref (match_operand 1 "" ""))
			   (pc)))
   (set (match_dup 0) (plus:X (match_dup 0) (const_int -1)))
   (unspec [(const_int 0)] UNSPEC_LOOP_END)
   (clobber (match_scratch:X 2))]
  "ISA_HAVE_LOOP && reload_completed
   && (MEM_P (operands[0]) || isa_loops_are_made)"
  [(const_int 0)]
{
  isa_split_loop_end (operands);
  DONE;
})

(define_insn "isa_loop"
  [(unspec_volatile [(match_operand:X 0 "register_operand" "r")
		     (label_ref (match_operand 1 "" ""))] UNSPECV_LOOP)]
  "ISA_HAVE_LOOP"
{
#ifdef ISA_TEXT_LOOP
  return ISA_TEXT_LOOP;
#else
  gcc_unreachable ();
#endif
})

(define_insn "nop"
  [(const_int 0)]
  ""
{ return ISA_TEXT_NOP; })

;; What was stored is what is executed from now on.  If no instruction is for
;; that, nothing is needed.
(define_expand "clear_cache"
  [(match_operand 0 "pmode_register_operand")
   (match_operand 1 "pmode_register_operand")]
  ""
{
#ifdef ISA_TEXT_INSTRUCTION_BARRIER
  emit_insn (gen_isa_instruction_barrier ());
#else
  /* Not nothing at all, else GCC calls __clear_cache, which is this too.  */
  emit_insn (gen_blockage ());
#endif
  DONE;
})

(define_insn "isa_instruction_barrier"
  [(unspec_volatile [(const_int 0)] UNSPECV_INSTRUCTIONS)]
  ""
{
#ifdef ISA_TEXT_INSTRUCTION_BARRIER
  return ISA_TEXT_INSTRUCTION_BARRIER;
#else
  gcc_unreachable ();
#endif
})

;; Memory that others use too.  Operations on a word, if there are instructions
;; for them, are in isa-insns.md.  All are as strong as they can be.

(define_expand "mem_thread_fence"
  [(match_operand:SI 0 "const_int_operand")]
  "ISA_HAVE_BARRIER"
{
  if (!is_mm_relaxed (memmodel_from_int (INTVAL (operands[0]))))
    {
      rtx memory = gen_rtx_MEM (BLKmode, gen_rtx_SCRATCH (Pmode));

      MEM_VOLATILE_P (memory) = 1;
      emit_insn (gen_isa_barrier (memory));
    }
  DONE;
})

(define_insn "isa_barrier"
  [(set (match_operand:BLK 0 "" "")
	(unspec_volatile:BLK [(match_dup 0)] UNSPECV_BARRIER))]
  "ISA_HAVE_BARRIER"
{ return ISA_TEXT_BARRIER; }
  [(set_attr "type" "atomic")])

;; Compare and swap: 0 if it was equal, 1 what was there, 2 the memory, 3 what is
;; expected, 4 what is to go there.
(define_expand "atomic_compare_and_swap<mode>"
  [(match_operand:SI 0 "register_operand")
   (match_operand:WHOLE 1 "register_operand")
   (match_operand:WHOLE 2 "memory_operand")
   (match_operand:WHOLE 3 "general_operand")
   (match_operand:WHOLE 4 "general_operand")
   (match_operand:SI 5 "const_int_operand")
   (match_operand:SI 6 "const_int_operand")
   (match_operand:SI 7 "const_int_operand")]
  "ISA_HAVE_RESERVED"
{
  isa_expand_compare_and_swap (operands);
  DONE;
})

(define_insn "isa_swap_if"
  [(set (match_operand:SI 0 "register_operand" "=&r")
	(match_operand:SI 1 "memory_operand" "+A"))
   (set (match_dup 1)
	(unspec_volatile:SI [(match_operand:X 2 "reg_or_0_operand" "rZ")
			     (match_operand:SI 3 "reg_or_0_operand" "rZ")]
			    UNSPECV_SWAP_IF))
   (clobber (match_scratch:SI 4 "=&r"))]
  "ISA_HAVE_RESERVED"
{ return ISA_TEXT_SWAP_IF; }
  [(set_attr "type" "atomic") (set (attr "length") (const_int LENGTH_SWAP_IF))])

(define_insn "isa_swap_if_word"
  [(set (match_operand:DI 0 "register_operand" "=&r")
	(match_operand:DI 1 "memory_operand" "+A"))
   (set (match_dup 1)
	(unspec_volatile:DI [(match_operand:DI 2 "reg_or_0_operand" "rZ")
			     (match_operand:DI 3 "reg_or_0_operand" "rZ")]
			    UNSPECV_SWAP_IF))
   (clobber (match_scratch:DI 4 "=&r"))]
  "ISA_HAVE_RESERVED && ISA_WIDE"
{ return ISA_TEXT_SWAP_IF_WORD; }
  [(set_attr "type" "atomic") (set (attr "length") (const_int LENGTH_SWAP_IF))])

;; Of the bits in 4 only, where 2 and 3 are already; 5 is the others.  Here and
;; above, what is compared has the sign above, as what was loaded has.
(define_insn "isa_swap_if_part"
  [(set (match_operand:SI 0 "register_operand" "=&r")
	(match_operand:SI 1 "memory_operand" "+A"))
   (set (match_dup 1)
	(unspec_volatile:SI [(match_operand:X 2 "reg_or_0_operand" "rZ")
			     (match_operand:SI 3 "reg_or_0_operand" "rZ")
			     (match_operand:X 4 "register_operand" "r")
			     (match_operand:SI 5 "register_operand" "r")]
			    UNSPECV_SWAP_IF))
   (clobber (match_scratch:SI 6 "=&r"))]
  "ISA_HAVE_RESERVED"
{ return ISA_TEXT_SWAP_IF_PART; }
  [(set_attr "type" "atomic")
   (set (attr "length") (const_int LENGTH_SWAP_IF_PART))])
