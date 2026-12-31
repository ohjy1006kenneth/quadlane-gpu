// Not part of the GPU. A small counter that shows how a UVM test works.
module counter #(
  parameter int WIDTH = 8
) (
  input  logic             clk,
  input  logic             rst_n,
  input  logic             enable,
  output logic [WIDTH-1:0] count
);

  always_ff @(posedge clk) begin
    if (!rst_n) count <= '0;
    else if (enable) count <= count + 1'b1;
  end

endmodule
