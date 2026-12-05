#include "Apps/ClearColorApp/ClearColorApp.h"
#include "Apps/TriangleApp/TriangleApp.h"
#include "Apps/StartDemoApp/StartDemoApp.h"

int main()
{
	//StartDemoApp app;
	//ClearColorApp app;
	TriangleApp app;
	return app.Run({});;
}