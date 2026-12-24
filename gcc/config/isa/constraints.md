;; Numbers and symbols; those of single instructions are in isa-insns.md.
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

(define_constraint "I"
  "A number that one instruction loads."
  (and (match_code "const_int")
       (match_test "IN_RANGE (ival, ISA_SMALL_MIN, ISA_SMALL_MAX)")))

(define_constraint "Q"
  "A number that one instruction adds."
  (and (match_code "const_int")
       (match_test "IN_RANGE (ival, ISA_ADD_MIN, ISA_ADD_MAX)")))

;; For people who write assembly: these are the same for RISC-V.
(define_constraint "J"
  "The number zero."
  (and (match_code "const_int")
       (match_test "ival == 0")))

(define_constraint "K"
  "A number of five bits, without a sign."
  (and (match_code "const_int")
       (match_test "IN_RANGE (ival, 0, 31)")))

(define_constraint "U"
  "A number with only an upper part."
  (and (match_code "const_int")
       (match_test "(ival & ((HOST_WIDE_INT_1 << ISA_UPPER_ZEROS) - 1)) == 0
		    && ival == sext_hwi (ival, 32)")))

(define_constraint "Z"
  "Zero, for which there is a register."
  (and (match_code "const_int,const_double,const_vector")
       (match_test "ISA_ZERO >= 0 && op == CONST0_RTX (mode)")))

(define_memory_constraint "A"
  "Memory at the address that a register holds."
  (and (match_code "mem")
       (match_test "REG_P (XEXP (op, 0))")))

(define_register_constraint "j" "TAIL_REGS"
  "A register that may have the address of a function that is called last.")

(define_constraint "S"
  "The name of a function."
  (match_code "symbol_ref"))
;; Those of their own, or the same as for integers.
(define_register_constraint "f"
  "ISA_NUMBERS ? NUMBER_REGS
   : ISA_HAVE_HF || ISA_HAVE_SF || ISA_HAVE_DF ? GENERAL_REGS : NO_REGS"
  "A register for floating-point numbers.")
