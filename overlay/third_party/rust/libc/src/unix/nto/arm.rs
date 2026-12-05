//! Definitions specific to QNX 6.5/6.6 on ARMv7 (BlackBerry 10)

use crate::prelude::*;

pub type wchar_t = u32;
pub type time_t = u32;

s! {
    pub struct arm_cpu_registers {
        pub gpr: [u32; 16],
        pub spsr: u32,
    }

    #[repr(align(8))]
    pub struct arm_fpu_registers {
        pub reg_x: [u64; 32],
        pub fpscr: u32,
        pub fpexc: u32,
        pub fpinst: u32,
        pub fpinst2: u32,
    }

    #[repr(align(8))]
    pub struct mcontext_t {
        pub cpu: crate::arm_cpu_registers,
        pub fpu: crate::arm_fpu_registers,
    }

    pub struct stack_t {
        pub ss_sp: *mut c_void,
        pub ss_size: size_t,
        pub ss_flags: c_int,
    }
}
