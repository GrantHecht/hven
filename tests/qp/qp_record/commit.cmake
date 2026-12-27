# Writes OUT, the header with the commit of the source tree REPO, at each build of hven_qp_record.
execute_process(COMMAND git -C "${REPO}" describe --always --abbrev=40 --dirty --exclude=*
    OUTPUT_VARIABLE _commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT _commit)
    set(_commit "unknown")
endif()
file(WRITE "${OUT}.tmp" "#define HVEN_QP_RECORD_COMMIT \"${_commit}\"\n")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
