/*
 * The whole Kernel_Library (user mode) import of this EBOOT.
 *
 * pspsdk's libpspuser stubs Kernel_Library but not sceKernelMemcpy/Memset.
 * Adding only those two here leaves this library's stubs split around other
 * libraries ("psp-fixup-imports: stubs out of order"). So this file owns the
 * library header and every Kernel_Library function the link needs; the
 * libpspuser members are then never pulled. If a later change needs another
 * Kernel_Library function, the link fails with a duplicate
 * __stub_module_Kernel_Library: add the function here.
 *
 * NIDs: LockLwMutex/UnlockLwMutex copied from libpspuser.a; Memcpy/Memset
 * from the PPSSPP NID database (psp-ghidra-scripts ppsspp_niddb).
 * Both behave like memcpy/memset and return dst.
 */
	.set noreorder

#include "pspimport.s"

	IMPORT_START	"Kernel_Library",0x00010000
	IMPORT_FUNC	"Kernel_Library",0xBEA46419,sceKernelLockLwMutex
	IMPORT_FUNC	"Kernel_Library",0x15B6446B,sceKernelUnlockLwMutex
	IMPORT_FUNC	"Kernel_Library",0x1839852A,sceKernelMemcpy
	IMPORT_FUNC	"Kernel_Library",0xA089ECA4,sceKernelMemset
