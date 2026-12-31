# Reference model

A C++ program that does the same job as the GPU, without the hardware timing. Tests run the model and the RTL on the same input and compare the results, so a difference points to a bug.

It will also replace the speed estimates in the architecture with real counts. Nothing is written yet.
