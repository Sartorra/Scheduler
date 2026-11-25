#include "app-window.h"
#include "private/slint_item_tree.h"

#ifdef __ANDROID__
extern "C" void slint_main()
#else
int main(int argc, char **argv)
#endif
{
    slint::ComponentHandle<AppWindow> ui = AppWindow::create();


    ui->run();
}


