;; What operands isa.md takes.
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

(define_predicate "reg_or_0_operand"
  (ior (match_operand 0 "register_operand")
       (and (match_code "const_int,const_double,const_vector")
	    (match_test "ISA_ZERO >= 0 && op == CONST0_RTX (mode)"))))

(define_predicate "isa_zero_operand"
  (and (match_code "const_int")
       (match_test "op == const0_rtx")))

(define_predicate "isa_symbolic_operand"
  (and (match_code "symbol_ref,label_ref,const")
       (match_test "isa_symbolic_p (op)")))

;; What one instruction moves.
(define_predicate "isa_move_operand"
  (ior (match_operand 0 "nonimmediate_operand")
       (and (match_code "const_int")
	    (ior (match_test "satisfies_constraint_I (op)")
		 (match_test "satisfies_constraint_U (op)")))
       (match_operand 0 "reg_or_0_operand")))

(define_predicate "isa_call_operand"
  (ior (match_operand 0 "register_operand")
       (match_code "symbol_ref")))

;; What a call at the end takes: a register, unless a single jump may do.
(define_predicate "isa_last_call_operand"
  (ior (match_operand 0 "register_operand")
       (match_test "isa_near_function_p (op)")))

;; One instruction, if it reaches.
(define_predicate "isa_direct_branch_operator"
  (and (match_code "eq,ne,lt,ltu,le,leu,gt,gtu,ge,geu")
       (match_test "isa_direct_branch_p (GET_CODE (op))")))

(define_predicate "isa_branch_operator"
  (and (match_code "eq,ne,lt,ltu,le,leu,gt,gtu,ge,geu")
       (match_test "isa_branch_p (GET_CODE (op))")))
