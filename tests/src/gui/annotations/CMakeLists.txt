set(TESTS
    testkadasannotation3drenderer.cpp
    testkadasannotationcontrollers.cpp
    testkadasannotationlayerlock.cpp
    testkadasannotationshadows.cpp
    testkadasmapitemtooltip.cpp
    testkadasmilx3dbillboards.cpp
    testkadasprojectmigration.cpp
)

foreach(TESTSRC ${TESTS})
  add_kadas_test(${TESTSRC} MODULE gui LINKEDLIBRARIES kadas_gui)
endforeach(TESTSRC)
