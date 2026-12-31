// The wires between the testbench and the counter.
interface counter_if #(
  parameter int WIDTH = 4
) (
  input logic clk
);

  logic             rst_n;
  logic             enable;
  logic [WIDTH-1:0] count;

  // Inputs change just after a rising clock edge, and values are read just
  // before one, so there is no doubt about which cycle sees them.
  clocking drive_cb @(posedge clk);
    default output #1;
    output rst_n, enable;
  endclocking

  clocking monitor_cb @(posedge clk);
    default input #1step;
    input rst_n, enable, count;
  endclocking

endinterface
