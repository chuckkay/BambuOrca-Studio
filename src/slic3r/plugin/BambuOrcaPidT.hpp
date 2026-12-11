// BAMBUORCA: no include guard on purpose -- include right before every CPython / pybind11 /
// Boost.Process include. On Windows one of Bambu Studio's dependency headers does
// "#define pid_t int" (src/slic3r/GUI/MediaPlayCtrl.cpp works around it the same way),
// which turns CPython's "typedef int pid_t;" (pyconfig.h) and Boost.Process'
// "typedef DWORD_ pid_t;" into "int int" / "DWORD_ int" compile errors.
#if defined(_WIN32) && defined(pid_t)
#undef pid_t
#endif
