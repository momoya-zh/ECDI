#include <ECDI/ECDI.h>

int main()
{
	ECDI::Application application;
	ECDI::Window& window = application.Create("Minimal ECDI Consumer", 480, 320);

	auto& root = window.GetRootWidget();
	root.SetLayout<ECDI::VerticalLayout>(0, true);
	root.EmplaceChild<ECDI::Panel>().SetStretch(1);

	window.Show();
	return application.Run();
}
