build_lib(
  LIBNAME rpl
  SOURCE_FILES
    helper/rpl-helper.cc
    model/rpl.cc
    model/rpl-header.cc
    model/rpl-instance.cc
    model/rpl-objective-function.cc
    model/rpl-of0.cc
    model/rpl-tables.cc
  HEADER_FILES
    helper/rpl-helper.h
    model/rpl.h
    model/rpl-header.h
    model/rpl-instance.h
    model/rpl-objective-function.h
    model/rpl-of0.h
    model/rpl-tables.h
  LIBRARIES_TO_LINK ${libinternet}
)
